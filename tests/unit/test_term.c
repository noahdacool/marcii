/*
 * Unit tests for src/term.c: whether output is a terminal, its width, and
 * whether color is on and how many colors it shows (SPEC.md § Color and
 * output; OP-10, OP-30, OP-32, OP-151 to OP-153).
 *
 * The width is measured on a pseudo-terminal this program opens and sizes
 * itself, so the checks do not depend on where the tests run.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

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

int main(void)
{
    unit_begin(&u, "term");
    test_depth();
    test_auto_color();
    test_color_setting();
    test_tty_and_width();
    return unit_end(&u);
}
