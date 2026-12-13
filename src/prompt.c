/*
 * prompt: numbered lists and the theme and font prompts. See prompt.h.
 */
#include "prompt.h"

#include <stdio.h>
#include <string.h>

#include "utf8.h"

/* ------------------------------------------------------------------ */
/* Lines (OP-39, OP-162).                                               */

/* A line being built, chopped at a width. */
struct line {
    struct arena *a;
    char *buf;
    size_t len;
    size_t cap;
    size_t col;   /* columns used */
    size_t limit; /* columns allowed; 0: no limit */
    int full;     /* a character did not fit: nothing more goes in */
};

static void put_bytes(struct line *l, const char *s, size_t n)
{
    if (l->len + n + 1 > l->cap) {
        size_t cap = l->cap == 0 ? 128 : l->cap;

        while (l->len + n + 1 > cap) {
            cap *= 2;
        }
        l->buf = arena_realloc(l->a, l->buf, l->cap, cap);
        l->cap = cap;
    }
    memcpy(l->buf + l->len, s, n);
    l->len += n;
    l->buf[l->len] = '\0';
}

/* Adds one character, w columns wide, unless the line is full. */
static void put_char(struct line *l, const char *s, size_t n, size_t w)
{
    if (l->full) {
        return;
    }
    if (l->limit > 0 && l->col + w > l->limit) {
        l->full = 1;
        return;
    }
    put_bytes(l, s, n);
    l->col += w;
}

static void put_spaces(struct line *l, size_t n)
{
    while (n-- > 0) {
        put_char(l, " ", 1, 1);
    }
}

/*
 * OP-162: a character that cannot be shown, such as a newline, a tab or
 * ESC, and a byte that is not UTF-8, show as a space. Returns the width
 * of c as shown, and points *s and *n at what shows it.
 */
static size_t shown(uint32_t c, const char **s, size_t *n)
{
    int w = c == UTF8_INVALID ? -1 : utf8_width(c);

    if (w < 0) {
        *s = " ";
        *n = 1;
        return 1;
    }
    return (size_t)w;
}

/* Adds text, as shown; returns its width, as if nothing were chopped. */
static size_t put_text(struct line *l, const char *text)
{
    size_t len = strlen(text);
    size_t width = 0;
    size_t i = 0;

    while (i < len) {
        size_t n;
        uint32_t c = utf8_decode(text + i, len - i, &n);
        const char *s = text + i;
        size_t k = n;
        size_t w = shown(c, &s, &k);

        put_char(l, s, k, w);
        width += w;
        i += n;
    }
    return width;
}

/* The width of text, as put_text shows it. */
static size_t text_width(const char *text)
{
    size_t len = strlen(text);
    size_t width = 0;
    size_t i = 0;

    while (i < len) {
        size_t n;
        uint32_t c = utf8_decode(text + i, len - i, &n);
        const char *s;
        size_t k;

        width += shown(c, &s, &k);
        i += n;
    }
    return width;
}

static size_t digits(size_t n)
{
    size_t d = 1;

    while (n >= 10) {
        n /= 10;
        d++;
    }
    return d;
}

void prompt_columns(const struct prompt_list *list,
                    struct prompt_columns *out)
{
    size_t i;

    out->number = digits(list->count);
    out->name = 0;
    for (i = 0; i < list->count; i++) {
        size_t w = text_width(list->name(list->ctx, i));

        if (w > out->name) {
            out->name = w;
        }
    }
}

char *prompt_line(const struct prompt_list *list,
                  const struct prompt_columns *cols, size_t i,
                  const char *description, int width, struct arena *a)
{
    struct line l;
    char number[24];
    size_t nlen;
    size_t name_width;

    memset(&l, 0, sizeof l);
    l.a = a;
    l.limit = width > 0 ? (size_t)width : 0;
    put_bytes(&l, "", 0);

    /* OP-39: a number starting at 1, the name, and the description. */
    nlen = (size_t)snprintf(number, sizeof number, "%zu", i + 1);
    put_spaces(&l, cols->number > nlen ? cols->number - nlen : 0);
    put_text(&l, number);
    put_spaces(&l, 2);
    name_width = put_text(&l, list->name(list->ctx, i));
    if (description != NULL && description[0] != '\0') {
        put_spaces(&l, cols->name > name_width ? cols->name - name_width
                                               : 0);
        put_spaces(&l, 2);
        put_text(&l, description);
    }
    /*
     * OP-162: a line does not end with blanks, as rendered rows do not,
     * even where the chop or a character shown as a space leaves one.
     */
    while (l.len > 0 && l.buf[l.len - 1] == ' ') {
        l.buf[--l.len] = '\0';
    }
    return l.buf;
}

/* ------------------------------------------------------------------ */
/* Answers (OP-42, OP-55, OP-160).                                      */

static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

long prompt_parse(const char *s, size_t len, size_t count)
{
    size_t start = 0;
    size_t end = len;
    unsigned long long n = 0;
    size_t i;

    while (start < end && is_blank(s[start])) {
        start++;
    }
    while (end > start && is_blank(s[end - 1])) {
        end--;
    }
    /* OP-55: Enter with no input shows the next page. */
    if (start == end) {
        return 0;
    }
    /* OP-160: the answer is a number, in decimal digits. */
    for (i = start; i < end; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return -1;
        }
        n = n * 10 + (unsigned long long)(s[i] - '0');
        if (n > count) {
            return -1;
        }
    }
    if (n < 1) {
        return -1;
    }
    return (long)n;
}

/* ------------------------------------------------------------------ */
/* Prompts (Settled; OP-42, OP-50, OP-55, OP-160, OP-161).              */

/* The longest answer kept; a longer one is invalid anyway. */
#define ANSWER_MAX 64

/* How reading one answer ended. */
enum answer {
    ANSWER_LINE,       /* a line ended by Enter, in buf */
    ANSWER_UNENDED,    /* a line ended by Ctrl+D, in buf */
    ANSWER_END,        /* Ctrl+D on an empty line, or no more input */
    ANSWER_INTERRUPTED /* Ctrl+C */
};

/*
 * Reads one line from the terminal into buf, without its newline. A line
 * that does not fit is kept as ANSWER_MAX + 1 bytes, too long for any
 * number. OP-161: Ctrl+D after some text ends the line, as Enter does; the
 * terminal hands that text over at the first Ctrl+D, so it takes two, as
 * in live mode (OP-41).
 */
static enum answer read_answer(struct term_tty *tty, char *buf, size_t *len)
{
    *len = 0;
    for (;;) {
        char chunk[256];
        long got = term_tty_read(tty, chunk, sizeof chunk);
        long i;

        if (got == TERM_INTERRUPTED) {
            return ANSWER_INTERRUPTED;
        }
        if (got <= 0) {
            return got == 0 && *len > 0 ? ANSWER_UNENDED : ANSWER_END;
        }
        for (i = 0; i < got; i++) {
            if (chunk[i] == '\n' || chunk[i] == '\r') {
                return ANSWER_LINE;
            }
            if (*len <= ANSWER_MAX) {
                buf[(*len)++] = chunk[i];
            }
        }
    }
}

/* Writes text to the terminal; a failure shows when the answer is read. */
static void say(struct term_tty *tty, const char *text)
{
    term_tty_write(tty, text, strlen(text));
}

/* Shows entries [*shown, *shown + page) of list, and the show more line. */
static void show_page(struct term_tty *tty, const struct prompt_list *list,
                      const struct prompt_columns *cols, int page,
                      size_t *shown)
{
    int width = term_tty_width(tty);
    size_t end = *shown + (size_t)page;
    size_t i;

    if (end > list->count || end < *shown) {
        end = list->count;
    }
    for (i = *shown; i < end; i++) {
        struct arena a;
        const char *d;
        char *line;

        arena_init(&a);
        d = list->description != NULL ? list->description(list->ctx, i)
                                      : NULL;
        line = prompt_line(list, cols, i, d, width, &a);
        say(tty, line);
        say(tty, "\n");
        arena_free(&a);
    }
    *shown = end;
    /* OP-50: while entries remain, the list ends with "show more". */
    if (*shown < list->count) {
        say(tty, "Press Enter to show more.\n");
    }
}

enum prompt_result prompt_ask(struct term_tty *tty, const char *heading,
                              const char *question,
                              const struct prompt_list *list, int page,
                              size_t *choice)
{
    struct prompt_columns cols;
    char ask[256];
    size_t shown = 0;

    /* OP-161: with nothing to choose from, there is no question. */
    if (list->count == 0) {
        return PROMPT_EMPTY;
    }
    if (page < 1) {
        page = 1;
    }
    prompt_columns(list, &cols);
    snprintf(ask, sizeof ask, "%s (1-%zu): ", question, list->count);
    say(tty, heading);
    say(tty, "\n");
    show_page(tty, list, &cols, page, &shown);
    for (;;) {
        char buf[ANSWER_MAX + 1];
        size_t len;
        long n;

        say(tty, ask);
        switch (read_answer(tty, buf, &len)) {
        case ANSWER_LINE:
            break;
        case ANSWER_UNENDED:
            /* OP-161: Enter did not end the line; the prompt does. */
            say(tty, "\n");
            break;
        case ANSWER_END:
            /* The cursor is left after the question: end its line. */
            say(tty, "\n");
            return PROMPT_ENDED;
        case ANSWER_INTERRUPTED:
            say(tty, "\n");
            return PROMPT_INTERRUPTED;
        }
        n = prompt_parse(buf, len, list->count);
        if (n > 0) {
            *choice = (size_t)n - 1;
            return PROMPT_CHOSEN;
        }
        /*
         * OP-55: Enter with no input shows the next page, the same size
         * as the first. After the last page it is invalid, and OP-42:
         * invalid input asks the question again.
         */
        if (n == 0 && shown < list->count) {
            show_page(tty, list, &cols, page, &shown);
        }
    }
}
