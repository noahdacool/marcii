/*
 * prompt: numbered lists, as -l prints them and the theme and font prompts
 * show them (SPEC.md § Interactive behavior; § Command-line interface,
 * -l; § Architecture, Terminal; OP-39, OP-42, OP-50, OP-55, OP-160 to
 * OP-162).
 *
 * A list is numbered from 1 in its order, the index's: sorted by name,
 * case-insensitively, so -l and the prompts give every font and theme the
 * same number (OP-42). Each entry is one line of three columns (OP-39,
 * OP-162): its number, right-aligned; its name; and its description, when
 * it has one. Two spaces separate the columns, and the names are padded
 * to the widest, so the descriptions line up. A character that cannot be
 * shown, such as a newline, a tab or ESC, and a byte that is not UTF-8,
 * shows as a space, so an entry stays on one line and cannot change the
 * terminal's state. A line is chopped at the width it is given, and does
 * not end with blanks.
 *
 * A prompt (Settled; OP-42, OP-50, OP-55, OP-160) writes to the terminal,
 * /dev/tty, and reads the answer from it, so it works when standard input
 * or output is redirected. With 40 themes and list_limit.themes at 2:
 *
 *     Themes:
 *      1  dark   Bold headings, quiet body text
 *      2  light
 *     Press Enter to show more.
 *     Theme number (1-40):
 *
 * It shows one page of entries at a time, at most the configured number
 * (list_limit), then the "show more" line while entries remain. The answer
 * is the number of any entry of the list, shown yet or not, with spaces
 * around it allowed. Enter with no answer shows the next page, the same
 * size as the first (OP-55). Anything else, Enter after the last page
 * included, is invalid, and the question is asked again (OP-42). Ctrl+D
 * ends the prompt without a choice (OP-161).
 */
#ifndef MARCII_PROMPT_H
#define MARCII_PROMPT_H

#include <stddef.h>

#include "arena.h"
#include "term.h"

/* A list of names, numbered from 1 in their order. */
struct prompt_list {
    size_t count;
    void *ctx;
    /* The name of entry i, from 0 to count - 1. */
    const char *(*name)(void *ctx, size_t i);
    /*
     * The description of entry i, or NULL for none. It may read the file
     * the entry names, and print the warnings of a broken one (OP-162).
     */
    const char *(*description)(void *ctx, size_t i);
};

/* The widths the lines of a list are lined up to, in columns. */
struct prompt_columns {
    size_t number; /* the digits of the last number */
    size_t name;   /* the widest name */
};

/* The columns of list's lines: every name is measured, none read. */
void prompt_columns(const struct prompt_list *list,
                    struct prompt_columns *out);

/*
 * The line that shows entry i of list (OP-39, OP-162), with description,
 * the entry's, or NULL: its number, right-aligned in cols->number columns,
 * two spaces, the name, then, when there is a description, the name padded
 * to cols->name columns, two spaces and the description. The line is
 * chopped at width columns, or not at all for 0; a wide character that
 * would cross the width is left out; and blanks at its end are dropped.
 * Returns it from a, NUL-terminated, without a newline.
 */
char *prompt_line(const struct prompt_list *list,
                  const struct prompt_columns *cols, size_t i,
                  const char *description, int width, struct arena *a);

/*
 * OP-160: reads the answer s[0..len), without its newline, to a prompt for
 * a list of count entries. Returns the entry's number, from 1 to count; 0
 * for an empty answer, which asks for the next page (OP-55); or -1 for an
 * invalid one (OP-42). Spaces and tabs around the number are allowed.
 */
long prompt_parse(const char *s, size_t len, size_t count);

/* How a prompt ended. */
enum prompt_result {
    PROMPT_CHOSEN,      /* an entry was chosen */
    PROMPT_EMPTY,       /* the list has no entries, so nothing was asked */
    PROMPT_ENDED,       /* Ctrl+D, or the terminal gave no more input */
    PROMPT_INTERRUPTED  /* Ctrl+C */
};

/*
 * Asks the user, on tty, to choose an entry of list (Settled; OP-42,
 * OP-50, OP-55): writes heading, such as "Themes:", then pages of page
 * entries (1 or more), then question, such as "Theme number", with the
 * range of numbers after it, and reads the answer. Sets *choice to the
 * index of the entry chosen, from 0, for PROMPT_CHOSEN.
 */
enum prompt_result prompt_ask(struct term_tty *tty, const char *heading,
                              const char *question,
                              const struct prompt_list *list, int page,
                              size_t *choice);

#endif
