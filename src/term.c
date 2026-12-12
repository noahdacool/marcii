/*
 * term: the terminal. See term.h.
 */
#include "term.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include "diag.h"

int term_is_tty(int fd)
{
    return isatty(fd) == 1;
}

int term_width(int fd)
{
    struct winsize ws;

    if (!term_is_tty(fd)) {
        return 0;
    }
    /*
     * OP-153: a terminal that cannot say how wide it is, or says 0, as a
     * serial line or a pseudo-terminal nobody has sized does, has no width.
     */
    memset(&ws, 0, sizeof ws);
    if (ioctl(fd, TIOCGWINSZ, &ws) != 0) {
        return 0;
    }
    return (int)ws.ws_col;
}

int term_auto_color_env(int tty, const char *no_color, const char *term)
{
    if (!tty) {
        return 0;
    }
    /*
     * OP-151: NO_COLOR asks for no color when it is set and not empty, as
     * no-color.org defines it.
     */
    if (no_color != NULL && no_color[0] != '\0') {
        return 0;
    }
    /*
     * OP-152: a terminal whose TERM is dumb, or unset, does not show
     * escape codes, as git and GNU grep assume.
     */
    if (term == NULL || term[0] == '\0' || strcmp(term, "dumb") == 0) {
        return 0;
    }
    return 1;
}

int term_color(enum config_color color, int tty)
{
    switch (color) {
    case CONFIG_COLOR_ALWAYS:
        return 1;
    case CONFIG_COLOR_NEVER:
        return 0;
    case CONFIG_COLOR_AUTO:
        break;
    }
    return term_auto_color_env(tty, getenv("NO_COLOR"), getenv("TERM"));
}

enum term_depth term_depth_env(const char *colorterm, const char *term)
{
    /* OP-10: COLORTERM first, then TERM, then the 16 colors. */
    if (colorterm != NULL
        && (strcmp(colorterm, "truecolor") == 0
            || strcmp(colorterm, "24bit") == 0)) {
        return TERM_DEPTH_RGB;
    }
    if (term != NULL && strstr(term, "256color") != NULL) {
        return TERM_DEPTH_256;
    }
    return TERM_DEPTH_16;
}

enum term_depth term_depth(void)
{
    return term_depth_env(getenv("COLORTERM"), getenv("TERM"));
}

/* ------------------------------------------------------------------ */
/* Ctrl+C and reading.                                                  */

/*
 * The SIGINT handler: it only sets diag's flag, the one thing a handler
 * may safely do (diag.h). The wait it interrupts sees the flag.
 */
static void on_interrupt(int sig)
{
    (void)sig;
    diag_interrupt();
}

void term_catch_interrupt(void)
{
    struct sigaction sa;
    struct sigaction old;

    /*
     * A job a shell starts in the background with SIGINT ignored keeps it
     * ignored, as programs that catch SIGINT do, so Ctrl+C typed for the
     * foreground job does not reach it.
     */
    if (sigaction(SIGINT, NULL, &old) == 0 && !(old.sa_flags & SA_SIGINFO)
        && old.sa_handler == SIG_IGN) {
        return;
    }
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_interrupt;
    sigemptyset(&sa.sa_mask);
    /*
     * A write that Ctrl+C interrupts carries on, so the output is never
     * cut short by an error; the waits below see Ctrl+C through pselect,
     * which is never restarted.
     */
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, NULL);
}

/*
 * Waits until fd has input, or Ctrl+C is pressed. Returns 1, or
 * TERM_INTERRUPTED, or TERM_ERROR with errno set.
 *
 * SIGINT is blocked while the flag is checked, and pselect unblocks it
 * only while it waits, so a Ctrl+C that comes between the check and the
 * wait still ends the wait.
 */
static int wait_input(int fd)
{
    sigset_t block;
    sigset_t old;
    sigset_t during;

    /*
     * select cannot watch such a descriptor; read then waits alone, or
     * says what is wrong with it.
     */
    if (fd < 0 || fd >= FD_SETSIZE) {
        return diag_interrupted() ? TERM_INTERRUPTED : 1;
    }
    sigemptyset(&block);
    sigaddset(&block, SIGINT);
    for (;;) {
        fd_set readable;
        int n;
        int e;

        if (sigprocmask(SIG_BLOCK, &block, &old) != 0) {
            return TERM_ERROR;
        }
        if (diag_interrupted()) {
            sigprocmask(SIG_SETMASK, &old, NULL);
            return TERM_INTERRUPTED;
        }
        during = old;
        sigdelset(&during, SIGINT);
        FD_ZERO(&readable);
        FD_SET(fd, &readable);
        n = pselect(fd + 1, &readable, NULL, NULL, NULL, &during);
        e = errno;
        sigprocmask(SIG_SETMASK, &old, NULL);
        if (n > 0) {
            return 1;
        }
        if (n < 0 && e != EINTR) {
            errno = e;
            return TERM_ERROR;
        }
        /* EINTR: Ctrl+C, which the loop sees, or another signal. */
    }
}

long term_read(int fd, char *buf, size_t n)
{
    for (;;) {
        ssize_t got;
        int w = wait_input(fd);

        if (w != 1) {
            return w;
        }
        got = read(fd, buf, n);
        if (got >= 0) {
            return (long)got;
        }
        if (errno != EINTR && errno != EAGAIN) {
            return TERM_ERROR;
        }
    }
}

int term_tty_open(struct term_tty *t)
{
    /*
     * OP-42: the terminal device, whatever standard input is. O_NOCTTY:
     * opening it never makes it a controlling terminal.
     */
    t->fd = open("/dev/tty", O_RDWR | O_NOCTTY);
    if (t->fd >= 0 && !term_is_tty(t->fd)) {
        close(t->fd);
        t->fd = -1;
    }
    return t->fd >= 0;
}

void term_tty_use(struct term_tty *t, int fd)
{
    t->fd = fd;
}

void term_tty_close(struct term_tty *t)
{
    if (t->fd >= 0) {
        close(t->fd);
    }
    t->fd = -1;
}

int term_tty_width(const struct term_tty *t)
{
    return t->fd >= 0 ? term_width(t->fd) : 0;
}

long term_tty_read(struct term_tty *t, char *buf, size_t n)
{
    if (t->fd < 0) {
        return TERM_ERROR;
    }
    return term_read(t->fd, buf, n);
}

int term_tty_write(struct term_tty *t, const char *s, size_t n)
{
    if (t->fd < 0) {
        return 0;
    }
    while (n > 0) {
        ssize_t w = write(t->fd, s, n);

        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return 0;
        }
        s += w;
        n -= (size_t)w;
    }
    return 1;
}

int term_tty_wait_key(struct term_tty *t, const char *keys)
{
    struct termios saved;
    struct termios keyed;
    int result = 0;

    if (t->fd < 0 || tcgetattr(t->fd, &saved) != 0) {
        return 0;
    }
    /*
     * OP-24: each key as it is pressed, not shown, so that the screen
     * stays as it was. Ctrl+C still sends SIGINT (ISIG). TCSANOW keeps the
     * keys typed before the wait.
     */
    keyed = saved;
    keyed.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    keyed.c_cc[VMIN] = 1;
    keyed.c_cc[VTIME] = 0;
    if (tcsetattr(t->fd, TCSANOW, &keyed) != 0) {
        return 0;
    }
    for (;;) {
        char c;
        long got = term_read(t->fd, &c, 1);

        if (got == 1) {
            if (c != '\0' && strchr(keys, c) != NULL) {
                result = 1;
                break;
            }
            continue;
        }
        result = got == TERM_INTERRUPTED ? TERM_INTERRUPTED : 0;
        break;
    }
    /* The terminal as it was, Ctrl+C or not. */
    tcsetattr(t->fd, TCSANOW, &saved);
    return result;
}
