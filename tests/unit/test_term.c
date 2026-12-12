/*
 * Unit tests for src/term.c: whether output is a terminal, its width, and
 * whether color is on and how many colors it shows (SPEC.md § Color and
 * output; OP-10, OP-30, OP-32, OP-151 to OP-153); reading what the user
 * types, the keys that end a pause, and Ctrl+C (§ Interactive behavior;
 * OP-24, OP-40 to OP-42, OP-74, OP-164).
 *
 * The width and the typing are checked on pseudo-terminals this program
 * opens itself, so the checks do not depend on where the tests run. Cases
 * that press Ctrl+C run in a child process, since Ctrl+C sets a flag for
 * the rest of the process.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "diag.h"
#include "term.h"
#include "unit.h"

static struct unit u;

static const char *depth_name(enum term_depth d)
{
    switch (d) {
    case TERM_DEPTH_16:
        return "16";
    case TERM_DEPTH_256:
        return "256";
    case TERM_DEPTH_RGB:
        return "24-bit";
    }
    return "?";
}

static void expect_depth(const char *colorterm, const char *term,
                         enum term_depth want, const char *name)
{
    enum term_depth got = term_depth_env(colorterm, term);

    unit_check_string(&u, depth_name(got), depth_name(want), name);
}

static void test_depth(void)
{
    expect_depth(NULL, NULL, TERM_DEPTH_16,
                 "OP-10: with no COLORTERM and no TERM, 16 colors");
    expect_depth("truecolor", NULL, TERM_DEPTH_RGB,
                 "OP-10: COLORTERM=truecolor gives 24-bit color");
    expect_depth("24bit", "xterm", TERM_DEPTH_RGB,
                 "OP-10: COLORTERM=24bit gives 24-bit color");
    expect_depth("truecolor", "xterm-256color", TERM_DEPTH_RGB,
                 "OP-10: COLORTERM comes before TERM");
    expect_depth(NULL, "xterm-256color", TERM_DEPTH_256,
                 "OP-10: a TERM that contains 256color gives 256 colors");
    expect_depth("", "screen-256color-bce", TERM_DEPTH_256,
                 "OP-10: 256color anywhere in TERM gives 256 colors");
    expect_depth("yes", "xterm", TERM_DEPTH_16,
                 "OP-10: another COLORTERM, with another TERM, gives 16 "
                 "colors");
    expect_depth("TrueColor", "xterm", TERM_DEPTH_16,
                 "OP-10: COLORTERM is matched exactly, in lower case");
    expect_depth(NULL, "xterm-color", TERM_DEPTH_16,
                 "OP-10: any other TERM gives 16 colors");
}

static void expect_auto(int tty, const char *no_color, const char *term,
                        int want, const char *name)
{
    unit_check_long(&u, term_auto_color_env(tty, no_color, term), want,
                    name);
}

static void test_auto_color(void)
{
    expect_auto(1, NULL, "xterm", 1,
                "OP-32: auto turns color on for a terminal when NO_COLOR is "
                "unset");
    expect_auto(0, NULL, "xterm", 0,
                "OP-32: auto leaves color off when output is not a "
                "terminal");
    expect_auto(1, "1", "xterm", 0,
                "OP-32: NO_COLOR turns color off on a terminal");
    expect_auto(1, "0", "xterm-256color", 0,
                "OP-32, OP-151: any value of NO_COLOR but the empty one "
                "turns color off, 0 too");
    expect_auto(1, "", "xterm", 1,
                "OP-151: NO_COLOR set to the empty string leaves color on, "
                "as no-color.org says");
    expect_auto(1, NULL, "dumb", 0,
                "OP-152: auto leaves color off when TERM is dumb");
    expect_auto(1, NULL, NULL, 0,
                "OP-152: auto leaves color off when TERM is unset");
    expect_auto(1, NULL, "", 0,
                "OP-152: auto leaves color off when TERM is empty");
    expect_auto(1, NULL, "dumb-emacs", 1,
                "OP-152: only TERM=dumb itself counts as dumb");
}

static void test_color_setting(void)
{
    /* term_color reads NO_COLOR and TERM only for auto. */
    unsetenv("NO_COLOR");
    setenv("TERM", "xterm", 1);
    unit_check_long(&u, term_color(CONFIG_COLOR_AUTO, 1), 1,
                    "OP-32: auto, on a terminal with TERM=xterm, is color");
    unit_check_long(&u, term_color(CONFIG_COLOR_AUTO, 0), 0,
                    "OP-32: auto, not on a terminal, is no color");
    unit_check_long(&u, term_color(CONFIG_COLOR_NEVER, 1), 0,
                    "OP-32: never turns color off on a terminal");
    unit_check_long(&u, term_color(CONFIG_COLOR_ALWAYS, 0), 1,
                    "OP-32: always turns color on when output is not a "
                    "terminal");
    setenv("NO_COLOR", "1", 1);
    unit_check_long(&u, term_color(CONFIG_COLOR_AUTO, 1), 0,
                    "OP-32: auto with NO_COLOR set is no color");
    unit_check_long(&u, term_color(CONFIG_COLOR_ALWAYS, 1), 1,
                    "OP-32: always overrides NO_COLOR");
    unsetenv("NO_COLOR");
    setenv("TERM", "dumb", 1);
    unit_check_long(&u, term_color(CONFIG_COLOR_ALWAYS, 1), 1,
                    "OP-32, OP-152: always colors a dumb terminal too");

    setenv("COLORTERM", "truecolor", 1);
    unit_check_string(&u, depth_name(term_depth()), "24-bit",
                      "OP-10: term_depth reads COLORTERM");
    unsetenv("COLORTERM");
    setenv("TERM", "xterm-256color", 1);
    unit_check_string(&u, depth_name(term_depth()), "256",
                      "OP-10: term_depth reads TERM");
}

/* Why open_pty failed. */
static char pty_error[256];

/*
 * Opens a pseudo-terminal sized columns by rows, and returns its terminal
 * side, or -1 with the reason in pty_error; *master gets the other side.
 */
static int open_pty(int *master, unsigned short columns, unsigned short rows)
{
    struct winsize ws;
    const char *name;
    int fd;

    *master = posix_openpt(O_RDWR | O_NOCTTY);
    if (*master < 0 || grantpt(*master) != 0 || unlockpt(*master) != 0
        || (name = ptsname(*master)) == NULL) {
        snprintf(pty_error, sizeof pty_error,
                 "cannot open a pseudo-terminal: %s", strerror(errno));
        return -1;
    }
    fd = open(name, O_RDWR | O_NOCTTY);
    if (fd < 0) {
        snprintf(pty_error, sizeof pty_error, "%s: %s", name,
                 strerror(errno));
        close(*master);
        return -1;
    }
    memset(&ws, 0, sizeof ws);
    ws.ws_col = columns;
    ws.ws_row = rows;
    if (ioctl(fd, TIOCSWINSZ, &ws) != 0) {
        snprintf(pty_error, sizeof pty_error, "TIOCSWINSZ: %s",
                 strerror(errno));
        close(fd);
        close(*master);
        return -1;
    }
    return fd;
}

static void test_tty_and_width(void)
{
    int fds[2];
    int master;
    int fd;

    if (pipe(fds) != 0) {
        unit_check(&u, 0, "a pipe for the checks below: %s",
                   strerror(errno));
        return;
    }
    unit_check_long(&u, term_is_tty(fds[1]), 0,
                    "OP-32: a pipe is not a terminal");
    unit_check_long(&u, term_width(fds[1]), 0,
                    "OP-30: a pipe has no terminal width");
    close(fds[0]);
    close(fds[1]);
    unit_check_long(&u, term_is_tty(-1), 0,
                    "a file descriptor that is not open is not a terminal");

    fd = open_pty(&master, 57, 20);
    if (!unit_check(&u, fd >= 0, "a pseudo-terminal opens")) {
        unit_detail("%s", pty_error);
    } else {
        unit_check_long(&u, term_is_tty(fd), 1,
                        "OP-32: a pseudo-terminal is a terminal");
        unit_check_long(&u, term_width(fd), 57,
                        "OP-30: the width is the terminal's own");
        close(fd);
        close(master);
    }

    fd = open_pty(&master, 0, 0);
    if (!unit_check(&u, fd >= 0, "a pseudo-terminal with no size opens")) {
        unit_detail("%s", pty_error);
    } else {
        unit_check_long(&u, term_is_tty(fd), 1,
                        "OP-32: a terminal with no size is a terminal");
        unit_check_long(&u, term_width(fd), 0,
                        "OP-153: a terminal that reports a width of 0 has "
                        "no width");
        close(fd);
        close(master);
    }
}

/* ------------------------------------------------------------------ */
/* Ctrl+C and reading (OP-24, OP-40 to OP-42, OP-74, OP-164).            */

static void sleep_ms(long ms)
{
    struct timespec ts;

    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static void test_read_pipe(void)
{
    int fds[2];
    char buf[16];
    long got;

    if (pipe(fds) != 0) {
        unit_check(&u, 0, "a pipe for the checks below: %s",
                   strerror(errno));
        return;
    }
    if (write(fds[1], "abc", 3) != 3) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    got = term_read(fds[0], buf, sizeof buf);
    unit_check(&u, got == 3 && memcmp(buf, "abc", 3) == 0,
               "OP-22: term_read reads what a pipe holds");
    close(fds[1]);
    unit_check_long(&u, term_read(fds[0], buf, sizeof buf), 0,
                    "OP-22: term_read gives 0 at the end of the input");
    close(fds[0]);
    errno = 0;
    unit_check(&u, term_read(-1, buf, sizeof buf) == TERM_ERROR
                       && errno != 0,
               "term_read reports an error, with errno set");
}

/* Ctrl+C pressed before a read waits: the read ends at once. */
static int interrupted_before_child(void *arg)
{
    int fds[2];
    char c;
    long got;

    (void)arg;
    if (pipe(fds) != 0) {
        return 99;
    }
    term_catch_interrupt();
    raise(SIGINT);
    got = term_read(fds[0], &c, 1);
    printf("flag %d, %s\n", diag_interrupted(),
           got == TERM_INTERRUPTED ? "interrupted" : "read");
    return 0;
}

/* Ctrl+C pressed while a read waits: the read ends. */
static int interrupted_during_child(void *arg)
{
    int fds[2];
    pid_t pid;
    char c;
    long got;

    (void)arg;
    if (pipe(fds) != 0) {
        return 99;
    }
    term_catch_interrupt();
    fflush(NULL);
    pid = fork();
    if (pid < 0) {
        return 98;
    }
    if (pid == 0) {
        /*
         * Gives the read time to start waiting, then presses Ctrl+C. Should
         * the read miss it, input ends the wait later, and the case fails
         * instead of hanging.
         */
        sleep_ms(200);
        kill(getppid(), SIGINT);
        sleep_ms(5000);
        if (write(fds[1], "x", 1) != 1) {
            _exit(1);
        }
        _exit(0);
    }
    got = term_read(fds[0], &c, 1);
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    printf("%s\n", got == TERM_INTERRUPTED ? "interrupted" : "read");
    return 0;
}

/* A job started with SIGINT ignored keeps it ignored. */
static int ignored_child(void *arg)
{
    struct sigaction sa;

    (void)arg;
    signal(SIGINT, SIG_IGN);
    term_catch_interrupt();
    raise(SIGINT);
    sigaction(SIGINT, NULL, &sa);
    printf("flag %d, ignored %d\n", diag_interrupted(),
           sa.sa_handler == SIG_IGN);
    return 0;
}

/* With no controlling terminal, as in a cron job, there is none to open. */
static int no_terminal_child(void *arg)
{
    struct term_tty t;
    char c;
    int opened;

    (void)arg;
    if (setsid() < 0) {
        printf("setsid: %s\n", strerror(errno));
        return 1;
    }
    opened = term_tty_open(&t);
    printf("open %d, fd %d", opened, t.fd);
    printf(", width %d", term_tty_width(&t));
    printf(", read %s", term_tty_read(&t, &c, 1) == TERM_ERROR ? "error"
                                                                : "?");
    printf(", write %d", term_tty_write(&t, "x", 1));
    printf(", key %d\n", term_tty_wait_key(&t, " "));
    term_tty_close(&t);
    return 0;
}

static void expect_child(int (*fn)(void *), const char *want,
                         const char *name)
{
    struct unit_child c;

    unit_run(&c, fn, NULL, 0);
    if (!unit_check(&u, c.status == 0 && strcmp(c.out, want) == 0, "%s",
                    name)) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("got", c.out);
        unit_detail_string("want", want);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
}

static void test_interrupt(void)
{
    expect_child(interrupted_before_child, "flag 1, interrupted\n",
                 "OP-74: Ctrl+C sets the interrupt flag instead of ending "
                 "the process, and a wait that starts after it ends at "
                 "once");
    expect_child(interrupted_during_child, "interrupted\n",
                 "OP-74: Ctrl+C ends a wait for input");
    expect_child(ignored_child, "flag 0, ignored 1\n",
                 "OP-74: SIGINT ignored as marcii starts, as in a "
                 "background job, stays ignored");
    expect_child(no_terminal_child,
                 "open 0, fd -1, width 0, read error, write 0, key 0\n",
                 "OP-42: with no terminal at all, there is no /dev/tty to "
                 "open, read or write, and no key to wait for");
}

/*
 * Sets the terminal on fd to its usual line mode, echo on, with no change
 * to what is written. Returns 1, or 0 after a failed check.
 */
static int line_mode(int fd)
{
    struct termios tio;

    if (tcgetattr(fd, &tio) != 0) {
        unit_check(&u, 0, "tcgetattr: %s", strerror(errno));
        return 0;
    }
    tio.c_oflag &= ~(tcflag_t)OPOST;
    tio.c_lflag |= ICANON | ECHO | ISIG;
    tio.c_iflag |= ICRNL;
    tio.c_cc[VEOF] = 4;
    tio.c_cc[VERASE] = 0x7f;
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        unit_check(&u, 0, "tcsetattr: %s", strerror(errno));
        return 0;
    }
    return 1;
}

/* Whether the terminal on fd is in line mode with echo, as line_mode set. */
static int in_line_mode(int fd)
{
    struct termios tio;

    return tcgetattr(fd, &tio) == 0 && (tio.c_lflag & ICANON)
           && (tio.c_lflag & ECHO);
}

/*
 * What the terminal has written or echoed, read from its other side until
 * nothing more comes for a tenth of a second.
 */
static size_t drain(int master, char *buf, size_t size)
{
    size_t len = 0;

    while (len + 1 < size) {
        struct pollfd p;
        ssize_t n;

        p.fd = master;
        p.events = POLLIN;
        p.revents = 0;
        if (poll(&p, 1, 100) <= 0) {
            break;
        }
        n = read(master, buf + len, size - 1 - len);
        if (n <= 0) {
            break;
        }
        len += (size_t)n;
    }
    buf[len] = '\0';
    return len;
}

static void test_typing(void)
{
    struct term_tty t;
    char buf[64];
    char echo[64];
    long got;
    int master;
    int fd = open_pty(&master, 33, 10);

    if (!unit_check(&u, fd >= 0, "a pseudo-terminal opens for typing")) {
        unit_detail("%s", pty_error);
        return;
    }
    if (!line_mode(fd)) {
        close(fd);
        close(master);
        return;
    }
    term_tty_use(&t, fd);
    unit_check_long(&u, term_tty_width(&t), 33,
                    "OP-160: the terminal's width, for the prompts");

    unit_check(&u, term_tty_write(&t, "hello", 5)
                       && drain(master, buf, sizeof buf) == 5
                       && strcmp(buf, "hello") == 0,
               "OP-42: term_tty_write writes to the terminal");

    if (write(master, "line one\r", 9) != 9) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    got = term_tty_read(&t, buf, sizeof buf);
    unit_check(&u, got == 9 && memcmp(buf, "line one\n", 9) == 0,
               "OP-41: term_tty_read reads a line at a time, Enter ending "
               "it");
    drain(master, echo, sizeof echo);

    if (write(master, "abd\x7f" "c\r", 6) != 6) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    got = term_tty_read(&t, buf, sizeof buf);
    unit_check(&u, got == 4 && memcmp(buf, "abc\n", 4) == 0,
               "OP-41: the terminal's own line editing: Backspace works "
               "within a line");
    drain(master, echo, sizeof echo);

    if (write(master, "\x04", 1) != 1) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    unit_check_long(&u, term_tty_read(&t, buf, sizeof buf), 0,
                    "OP-41: Ctrl+D on an empty line gives 0");

    if (write(master, "ab\x04", 3) != 3) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    got = term_tty_read(&t, buf, sizeof buf);
    unit_check(&u, got == 2 && memcmp(buf, "ab", 2) == 0,
               "OP-41: Ctrl+D on a line with text hands the text over, "
               "without a newline");
    drain(master, echo, sizeof echo);

    /* Keys typed before the wait count (OP-164). */
    if (write(master, "x\033y ", 4) != 4) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    unit_check_long(&u, term_tty_wait_key(&t, "\r\n "), 1,
                    "OP-24, OP-164: Space ends the wait for a key; other "
                    "keys, typed before the wait, are passed over");
    unit_check(&u, in_line_mode(fd),
               "OP-164: the terminal is put back in line mode, with echo, "
               "after the wait");
    drain(master, echo, sizeof echo);

    if (write(master, "q\r", 2) != 2) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    unit_check_long(&u, term_tty_wait_key(&t, "\r\n "), 1,
                    "OP-24: Enter ends the wait for a key");
    drain(master, echo, sizeof echo);

    if (write(master, "rest\r", 5) != 5) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    got = term_tty_read(&t, buf, sizeof buf);
    unit_check(&u, got == 5 && memcmp(buf, "rest\n", 5) == 0,
               "OP-164: what is typed after the key is left for the next "
               "read, in line mode again");

    term_tty_close(&t);
    unit_check_long(&u, t.fd, -1, "term_tty_close leaves no terminal");
    close(master);
}

/*
 * Waits, for at most ten seconds, until the terminal on fd has left line
 * mode, as the wait for a key in another process does. Returns 1, or 0.
 */
static int left_line_mode(int fd)
{
    int i;

    for (i = 0; i < 1000; i++) {
        struct termios tio;

        if (tcgetattr(fd, &tio) == 0 && !(tio.c_lflag & ICANON)
            && !(tio.c_lflag & ECHO)) {
            return 1;
        }
        sleep_ms(10);
    }
    return 0;
}

/*
 * Starts a child that waits for Space on the terminal fd, with Ctrl+C
 * caught, and exits with 0 when the wait gives 1, 2 when it gives
 * TERM_INTERRUPTED, and 1 otherwise. Returns its process ID.
 */
static pid_t start_waiter(int fd, int master)
{
    pid_t pid;

    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        struct term_tty t;
        int r;

        close(master);
        term_catch_interrupt();
        term_tty_use(&t, fd);
        r = term_tty_wait_key(&t, " ");
        _exit(r == 1 ? 0 : r == TERM_INTERRUPTED ? 2 : 1);
    }
    return pid;
}

static int exit_code(pid_t pid)
{
    int status;

    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
}

static void test_wait_key(void)
{
    char echo[64];
    pid_t pid;
    int master;
    int fd = open_pty(&master, 80, 24);

    if (!unit_check(&u, fd >= 0, "a pseudo-terminal opens for a pause")) {
        unit_detail("%s", pty_error);
        return;
    }
    if (!line_mode(fd)) {
        close(fd);
        close(master);
        return;
    }

    pid = start_waiter(fd, master);
    if (!unit_check(&u, pid > 0 && left_line_mode(fd),
                    "OP-164: while it waits for a key, the terminal gives "
                    "each key as it is pressed, without showing it")) {
        if (pid > 0) {
            kill(pid, SIGKILL);
            waitpid(pid, NULL, 0);
        }
        close(fd);
        close(master);
        return;
    }
    if (write(master, "ab ", 3) != 3) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    unit_check_long(&u, exit_code(pid), 0,
                    "OP-24: the key pressed during the wait ends it");
    unit_check_long(&u, (long)drain(master, echo, sizeof echo), 0,
                    "OP-164: the keys pressed during the wait are not "
                    "shown");
    unit_check(&u, in_line_mode(fd),
               "OP-164: the terminal is put back as it was after the key");

    pid = start_waiter(fd, master);
    if (!unit_check(&u, pid > 0 && left_line_mode(fd),
                    "the wait starts again in another process")) {
        if (pid > 0) {
            kill(pid, SIGKILL);
            waitpid(pid, NULL, 0);
        }
        close(fd);
        close(master);
        return;
    }
    kill(pid, SIGINT);
    unit_check_long(&u, exit_code(pid), 2,
                    "OP-74: Ctrl+C ends the wait for a key");
    unit_check(&u, in_line_mode(fd),
               "OP-164: the terminal is put back as it was after Ctrl+C");
    close(fd);
    close(master);
}

int main(void)
{
    unit_begin(&u, "term");
    test_depth();
    test_auto_color();
    test_color_setting();
    test_tty_and_width();
    test_read_pipe();
    test_interrupt();
    test_typing();
    test_wait_key();
    return unit_end(&u);
}
