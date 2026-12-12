/*
 * Unit tests for src/live.c: live mode's batches (SPEC.md § Interactive
 * behavior; § Architecture, Live mode; OP-40, OP-41, OP-165).
 *
 * Live mode reads a pseudo-terminal this program opens itself, in the
 * terminal's own line mode: what a case types is written to it ahead, and
 * what live mode writes is read back from it. Each case runs in a child
 * process, since its last batch presses Ctrl+C, which sets a flag for the
 * rest of the process.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "live.h"
#include "term.h"
#include "unit.h"

static struct unit u;

/*
 * Opens a pseudo-terminal in line mode that neither echoes what is typed
 * nor changes what is written, and returns its terminal side, or -1 after
 * printing why; *master gets the other side.
 */
static int open_pty(int *master)
{
    struct termios tio;
    const char *name;
    int fd;

    *master = posix_openpt(O_RDWR | O_NOCTTY);
    if (*master < 0 || grantpt(*master) != 0 || unlockpt(*master) != 0
        || (name = ptsname(*master)) == NULL) {
        printf("cannot open a pseudo-terminal: %s\n", strerror(errno));
        return -1;
    }
    fd = open(name, O_RDWR | O_NOCTTY);
    if (fd < 0 || tcgetattr(fd, &tio) != 0) {
        printf("%s: %s\n", name, strerror(errno));
        return -1;
    }
    tio.c_oflag &= ~(tcflag_t)OPOST;
    tio.c_lflag &= ~(tcflag_t)(ECHO | ECHONL);
    tio.c_lflag |= ICANON;
    tio.c_cc[VEOF] = 4;
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        printf("tcsetattr: %s\n", strerror(errno));
        return -1;
    }
    return fd;
}

/* What the batches were, each in brackets, and when to press Ctrl+C. */
struct batches {
    char text[512];
    int left; /* batches before Ctrl+C */
};

static int on_batch(void *ctx, const char *text, size_t len)
{
    struct batches *b = ctx;
    size_t used = strlen(b->text);

    snprintf(b->text + used, sizeof b->text - used, "[%.*s]", (int)len,
             text);
    if (--b->left == 0) {
        raise(SIGINT);
    }
    return 1;
}

/* Prints the bytes of s, with \n for a newline. */
static void print_escaped(const char *s, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (s[i] == '\n') {
            fputs("\\n", stdout);
        } else {
            putchar(s[i]);
        }
    }
}

static const char *result_name(enum live_result r)
{
    switch (r) {
    case LIVE_INTERRUPTED:
        return "interrupted";
    case LIVE_STOPPED:
        return "stopped";
    case LIVE_ENDED:
        return "ended";
    }
    return "?";
}

/*
 * Types arg's keys on a new terminal, runs live mode until its second
 * batch, which presses Ctrl+C, and prints the batches, how live mode
 * ended and what it wrote to the terminal.
 */
static int typed_child(void *arg)
{
    const char *keys = arg;
    struct batches b;
    struct term_tty t;
    enum live_result r;
    char out[256];
    ssize_t n = 0;
    struct pollfd p;
    int master;
    int fd = open_pty(&master);

    if (fd < 0) {
        return 1;
    }
    term_catch_interrupt();
    if (write(master, keys, strlen(keys)) != (ssize_t)strlen(keys)) {
        printf("write: %s\n", strerror(errno));
        return 1;
    }
    b.text[0] = '\0';
    b.left = 2;
    term_tty_use(&t, fd);
    r = live_run(&t, on_batch, &b);
    p.fd = master;
    p.events = POLLIN;
    p.revents = 0;
    if (poll(&p, 1, 100) > 0) {
        n = read(master, out, sizeof out);
    }
    printf("%s ", result_name(r));
    print_escaped(b.text, strlen(b.text));
    putchar(' ');
    print_escaped(out, n > 0 ? (size_t)n : 0);
    putchar('\n');
    return 0;
}

static void expect_typed(const char *keys, const char *want,
                         const char *name)
{
    struct unit_child c;

    unit_run(&c, typed_child, (void *)keys, 0);
    if (!unit_check(&u, c.status == 0 && strcmp(c.out, want) == 0, "%s",
                    name)) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("got", c.out);
        unit_detail_string("want", want);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
}

/* A batch that ends live mode, as when the output can no longer be written. */
static int stop_batch(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    (void)text;
    (void)len;
    return 0;
}

static void test_batches(void)
{
    struct term_tty t;
    int fds[2];

    expect_typed("one\n\x04two\nthree\n\x04",
                 "interrupted [one\\n][two\\nthree\\n] \n",
                 "OP-40, OP-41: Ctrl+D on an empty line hands over the "
                 "batch typed since the last one, lines and all");
    expect_typed("\x04\x04one\n\x04\x04two\n\x04",
                 "interrupted [one\\n][two\\n] \n",
                 "OP-41: Ctrl+D with nothing typed since the last batch "
                 "renders nothing");
    expect_typed("one\x04\x04two\n\x04",
                 "interrupted [one][two\\n] \\n\n",
                 "OP-41, OP-165: on a line with text, Ctrl+D twice hands "
                 "it over; a batch that does not end with a newline gets "
                 "one written to the terminal first");

    /* A batch callback that says stop ends live mode. */
    if (pipe(fds) != 0) {
        unit_check(&u, 0, "a pipe for the checks below: %s",
                   strerror(errno));
        return;
    }
    if (write(fds[1], "text\n", 5) != 5) {
        unit_check(&u, 0, "write: %s", strerror(errno));
    }
    close(fds[1]);
    term_tty_use(&t, fds[0]);
    unit_check_string(&u, result_name(live_run(&t, stop_batch, NULL)),
                      "stopped",
                      "live mode ends when a batch cannot be rendered");
    close(fds[0]);

    /* Input that is not a terminal ends, as a terminal never does. */
    if (pipe(fds) != 0) {
        unit_check(&u, 0, "a pipe for the checks below: %s",
                   strerror(errno));
        return;
    }
    close(fds[1]);
    term_tty_use(&t, fds[0]);
    unit_check_string(&u, result_name(live_run(&t, stop_batch, NULL)),
                      "ended",
                      "live mode ends at the end of input that is not a "
                      "terminal");
    close(fds[0]);
}

int main(void)
{
    unit_begin(&u, "live");
    test_batches();
    return unit_end(&u);
}
