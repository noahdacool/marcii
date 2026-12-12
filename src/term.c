/*
 * term: the terminal output goes to. See term.h.
 */
#include "term.h"

#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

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
