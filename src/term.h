/*
 * term: the terminal (SPEC.md § Color and output; § Wrapping;
 * § Interactive behavior; § Architecture, Terminal; OP-10, OP-30, OP-32,
 * OP-40 to OP-42, OP-74, OP-151 to OP-153).
 *
 * term.c, with prompt.c, is the one module that touches the terminal
 * (§ Architecture). It says whether output goes to a terminal, how wide
 * that terminal is, whether color is on and how many colors the terminal
 * shows; it reads what the user types; and it catches Ctrl+C. Turning
 * colors into escape codes is output.c's job.
 *
 * - Width (OP-30): the terminal's own, from ioctl(TIOCGWINSZ). A terminal
 *   that reports a width of 0, or none at all, has no width, and output to
 *   it is not limited (OP-153).
 * - Color (OP-32): --color, else the config's color key, decides; auto,
 *   the default, turns color on when output is a terminal and the
 *   environment does not ask for none: NO_COLOR is unset or empty
 *   (OP-151), and TERM is set and not dumb (OP-152).
 * - Depth (OP-10): 24-bit color when COLORTERM is truecolor or 24bit, 256
 *   colors when TERM contains 256color, otherwise the 16 named colors.
 * - Typing (OP-41, OP-42): prompts, the keys that end a pause and live
 *   mode read the terminal device, /dev/tty, so they still work when
 *   standard input is piped (struct term_tty). A run with no terminal at
 *   all, such as a cron job, has none to read.
 * - Ctrl+C (OP-40, OP-74): term_catch_interrupt makes Ctrl+C set diag's
 *   interrupt flag instead of killing marcii at once, so a pause can put
 *   the terminal back as it was and live mode can end with code 0. Every
 *   wait for input here ends when Ctrl+C is pressed, before or during it;
 *   the code that waits decides what happens next.
 */
#ifndef MARCII_TERM_H
#define MARCII_TERM_H

#include <stddef.h>

#include "config.h"

/* How many colors a terminal shows (OP-10). */
enum term_depth {
    TERM_DEPTH_16,  /* the 16 named ANSI colors */
    TERM_DEPTH_256, /* xterm's 256 colors */
    TERM_DEPTH_RGB  /* 24-bit color */
};

/* Whether fd is a terminal. */
int term_is_tty(int fd);

/*
 * OP-30, OP-153: the width of the terminal on fd, in columns. 0 when fd is
 * not a terminal, or the terminal reports no width.
 */
int term_width(int fd);

/*
 * OP-32: whether output takes colors under the setting color, the result
 * of --color and the config's color key: always, never, or auto, which
 * turns color on when tty is 1, for output that goes to a terminal, and the
 * environment allows it (see term_auto_color_env).
 */
int term_color(enum config_color color, int tty);

/* OP-10: how many colors the terminal shows, from COLORTERM and TERM. */
enum term_depth term_depth(void);

/*
 * The decisions above, from the values of the environment variables
 * NO_COLOR, TERM and COLORTERM, each NULL when unset, for tests.
 *
 * term_auto_color_env is what auto decides (OP-32): color is on when tty
 * is 1, no_color is unset or empty (OP-151), and term is set and not
 * "dumb" (OP-152).
 */
int term_auto_color_env(int tty, const char *no_color, const char *term);
enum term_depth term_depth_env(const char *colorterm, const char *term);

/* ------------------------------------------------------------------ */
/* Ctrl+C and reading.                                                  */

/* What a read or a wait gives besides bytes. */
enum {
    TERM_ERROR = -1,      /* the read failed, or there is no terminal */
    TERM_INTERRUPTED = -2 /* Ctrl+C was pressed (diag_interrupted) */
};

/*
 * From now on, Ctrl+C sets diag's interrupt flag (diag_interrupt) rather
 * than ending marcii at once, and the waits below end when it is pressed.
 * Interrupted writes carry on. When SIGINT is ignored as marcii starts, as
 * in a job a shell runs in the background, it stays ignored.
 */
void term_catch_interrupt(void);

/*
 * Reads up to n bytes from fd, which may be a terminal, a pipe or a file,
 * so that Ctrl+C ends the wait. Returns how many bytes were read, 0 at the
 * end of the input, TERM_INTERRUPTED when Ctrl+C has been pressed, before
 * the call or during it, or TERM_ERROR, with errno set.
 */
long term_read(int fd, char *buf, size_t n);

/*
 * The terminal the user types on (OP-42). fd is -1 when there is none.
 */
struct term_tty {
    int fd;
};

/*
 * Opens /dev/tty, the terminal of the run. Returns 1, or 0, with t->fd -1,
 * when marcii has no terminal at all, as in a cron job or CI (OP-42).
 */
int term_tty_open(struct term_tty *t);

/* For tests: fd, a terminal the caller opened, becomes t's terminal. */
void term_tty_use(struct term_tty *t, int fd);

/* Closes t's terminal, if it has one. */
void term_tty_close(struct term_tty *t);

/* The width of t's terminal, as term_width gives it; 0 without one. */
int term_tty_width(const struct term_tty *t);

/*
 * Reads what the user types, up to n bytes, as term_read does, in the
 * terminal's own mode: normally a line at a time, with the terminal's own
 * line editing (OP-41), and 0 for Ctrl+D on an empty line. TERM_ERROR when
 * t has no terminal.
 */
long term_tty_read(struct term_tty *t, char *buf, size_t n);

/* Writes s[0..n) to t's terminal. Returns 1, or 0 when that fails. */
int term_tty_write(struct term_tty *t, const char *s, size_t n);

/*
 * Waits for the user to press one of the keys in keys, single bytes such
 * as "\r\n " for Enter and Space (OP-24). Meanwhile the terminal gives each
 * key as it is pressed, without showing it; other keys are ignored. Keys
 * typed before the wait count. The terminal is put back as it was before
 * this returns. Returns 1 for one of the keys, TERM_INTERRUPTED when Ctrl+C
 * was pressed, and 0 when t has no terminal or it gives no more input.
 */
int term_tty_wait_key(struct term_tty *t, const char *keys);

#endif
