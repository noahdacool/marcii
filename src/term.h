/*
 * term: the terminal output goes to (SPEC.md § Color and output;
 * § Wrapping; § Architecture, Terminal; OP-10, OP-30, OP-32, OP-151 to
 * OP-153).
 *
 * term.c, with prompt.c from M11, is the one module that touches the
 * terminal (§ Architecture). It says whether output goes to a terminal,
 * how wide that terminal is, whether color is on, and how many colors the
 * terminal shows. Turning colors into escape codes is output.c's job.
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
 */
#ifndef MARCII_TERM_H
#define MARCII_TERM_H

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

#endif
