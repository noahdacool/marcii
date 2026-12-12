/*
 * output: rows of cells to bytes. See output.h.
 */
#include "output.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "diag.h"
#include "utf8.h"

/* ------------------------------------------------------------------ */
/* Colors (OP-10, OP-150).                                              */

/* The 16 named colors as xterm shows them unless told otherwise. */
static const uint32_t named_rgb[16] = {
    0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd,
    0xe5e5e5, 0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff,
    0x00ffff, 0xffffff
};

/*
 * The red, green and blue of 256-color index n, as 0xRRGGBB: 0 to 15 are
 * the named colors, 16 to 231 a 6x6x6 cube and 232 to 255 a ramp of grays,
 * as xterm draws them.
 */
static uint32_t index_rgb(uint32_t n)
{
    static const uint32_t level[6] = { 0x00, 0x5f, 0x87, 0xaf, 0xd7, 0xff };
    uint32_t g;

    if (n < 16) {
        return named_rgb[n];
    }
    if (n < 232) {
        n -= 16;
        return level[n / 36] << 16 | level[n / 6 % 6] << 8 | level[n % 6];
    }
    g = 8 + 10 * (n - 232);
    return g << 16 | g << 8 | g;
}

/* The squared distance between two colors' red, green and blue. */
static unsigned long distance(uint32_t a, uint32_t b)
{
    long dr = (long)(a >> 16 & 0xff) - (long)(b >> 16 & 0xff);
    long dg = (long)(a >> 8 & 0xff) - (long)(b >> 8 & 0xff);
    long db = (long)(a & 0xff) - (long)(b & 0xff);

    return (unsigned long)(dr * dr + dg * dg + db * db);
}

/* The index from lo to hi - 1 nearest to rgb; the lowest wins a tie. */
static uint32_t nearest(uint32_t rgb, uint32_t lo, uint32_t hi)
{
    uint32_t best = lo;
    unsigned long best_d = distance(rgb, index_rgb(lo));
    uint32_t i;

    for (i = lo + 1; i < hi; i++) {
        unsigned long d = distance(rgb, index_rgb(i));

        if (d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

struct theme_color output_downgrade(struct theme_color c,
                                    enum term_depth depth)
{
    struct theme_color out = c;

    switch (c.kind) {
    case THEME_COLOR_UNSET:
    case THEME_COLOR_NAMED:
        /* A named color is the terminal's own, at every depth. */
        break;
    case THEME_COLOR_INDEX:
        if (depth == TERM_DEPTH_16) {
            /* Indexes 0 to 15 are the named colors themselves. */
            out.kind = THEME_COLOR_NAMED;
            out.value = c.value < 16 ? c.value
                                     : nearest(index_rgb(c.value), 0, 16);
        }
        break;
    case THEME_COLOR_RGB:
        /*
         * OP-150: in 256 colors, never one of the first 16, whose looks
         * each terminal sets for itself.
         */
        if (depth == TERM_DEPTH_256) {
            out.kind = THEME_COLOR_INDEX;
            out.value = nearest(c.value, 16, 256);
        } else if (depth == TERM_DEPTH_16) {
            out.kind = THEME_COLOR_NAMED;
            out.value = nearest(c.value, 0, 16);
        }
        break;
    }
    return out;
}

/* ------------------------------------------------------------------ */
/* Looks: what SGR codes give a cell.                                   */

/* A cell's colors and attributes, as the terminal is told them. */
struct look {
    unsigned attributes;   /* THEME_ATTR_* bits */
    struct theme_color fg; /* in a form the terminal shows */
    struct theme_color bg;
};

/* The look of a cell with no style, which no code changes. */
static const struct look plain_look;

/* SGR codes for the attributes, in the order of the THEME_ATTR_* bits. */
static const unsigned attribute_codes[] = {
    1, /* bold */
    2, /* dim */
    3, /* italic */
    4, /* underline */
    7  /* reverse */
};

#define ATTRIBUTE_COUNT (sizeof attribute_codes / sizeof attribute_codes[0])

static void look_of(const struct output *o, const struct style *st,
                    struct look *out)
{
    *out = plain_look;
    if (st == NULL) {
        return;
    }
    out->attributes = st->attributes & ((1u << ATTRIBUTE_COUNT) - 1);
    out->fg = output_downgrade(st->color, o->depth);
    out->bg = output_downgrade(st->background, o->depth);
}

static int same_color(const struct theme_color *a,
                      const struct theme_color *b)
{
    return a->kind == b->kind
           && (a->kind == THEME_COLOR_UNSET || a->value == b->value);
}

static int same_look(const struct look *a, const struct look *b)
{
    return a->attributes == b->attributes && same_color(&a->fg, &b->fg)
           && same_color(&a->bg, &b->bg);
}

static int is_plain(const struct look *l)
{
    return same_look(l, &plain_look);
}

/*
 * OP-155: whether a blank in look l shows: a background colors it, and so
 * do reverse, which shows the foreground there, and underline.
 */
static int blank_shows(const struct look *l)
{
    return l->bg.kind != THEME_COLOR_UNSET
           || (l->attributes & (THEME_ATTR_REVERSE | THEME_ATTR_UNDERLINE));
}

/* The look of the style asked for last, kept for the cells after it. */
struct look_cache {
    const struct output *o;
    const struct style *style;
    int valid;
    struct look look;
};

static const struct look *cached_look(struct look_cache *c,
                                      const struct style *st)
{
    if (!c->valid || c->style != st) {
        look_of(c->o, st, &c->look);
        c->style = st;
        c->valid = 1;
    }
    return &c->look;
}

/* Appends the SGR parameter p to buf[*n], after a ';' unless it is first. */
static void param(char *buf, size_t *n, unsigned p)
{
    char digits[12];
    size_t len = 0;

    if (buf[*n - 1] != '[') {
        buf[(*n)++] = ';';
    }
    do {
        digits[len++] = (char)('0' + p % 10);
        p /= 10;
    } while (p > 0);
    while (len > 0) {
        buf[(*n)++] = digits[--len];
    }
}

/*
 * The parameters of color c (OP-10): 30 to 37 and 90 to 97 for the named
 * colors, 38;5;N for an index and 38;2;R;G;B for 24-bit color, 10 more
 * (40, 100, 48) for a background.
 */
static void color_params(char *buf, size_t *n, const struct theme_color *c,
                         int background)
{
    unsigned shift = background ? 10 : 0;

    switch (c->kind) {
    case THEME_COLOR_UNSET:
        break;
    case THEME_COLOR_NAMED:
        param(buf, n, (c->value < 8 ? 30 + c->value : 90 + c->value - 8)
                          + shift);
        break;
    case THEME_COLOR_INDEX:
        param(buf, n, 38 + shift);
        param(buf, n, 5);
        param(buf, n, c->value);
        break;
    case THEME_COLOR_RGB:
        param(buf, n, 38 + shift);
        param(buf, n, 2);
        param(buf, n, c->value >> 16 & 0xff);
        param(buf, n, c->value >> 8 & 0xff);
        param(buf, n, c->value & 0xff);
        break;
    }
}

/* Longest code: ESC [ 0;1;2;3;4;7;38;2;255;255;255;48;2;255;255;255 m. */
#define SGR_MAX 64

/*
 * The SGR code that changes the look from `from` to `to`: ESC[0m back to
 * the plain look; otherwise every parameter of `to`, after a 0 that resets
 * `from` when it is not plain. Returns the code's length.
 */
static size_t sgr(const struct look *from, const struct look *to,
                  char *buf)
{
    size_t n = 0;
    size_t i;

    buf[n++] = '\033';
    buf[n++] = '[';
    if (is_plain(to) || !is_plain(from)) {
        param(buf, &n, 0);
    }
    for (i = 0; i < ATTRIBUTE_COUNT; i++) {
        if (to->attributes & (1u << i)) {
            param(buf, &n, attribute_codes[i]);
        }
    }
    color_params(buf, &n, &to->fg, 0);
    color_params(buf, &n, &to->bg, 1);
    buf[n++] = 'm';
    return n;
}

/* ------------------------------------------------------------------ */
/* Streams.                                                             */

/*
 * A failed write is a runtime error, reported once (OP-43): "write error"
 * for standard output, as for -h and --version, and the file's name for
 * the -o file (OP-154).
 */
static void fail(struct output_stream *s)
{
    int e = errno;

    if (s->failed) {
        return;
    }
    s->failed = 1;
    if (s->name == NULL) {
        diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(e));
    } else {
        diag_error(DIAG_EXIT_RUNTIME, "cannot write %s: %s", s->name,
                   strerror(e));
    }
}

static void put(struct output_stream *s, const char *p, size_t n)
{
    if (s->failed || n == 0) {
        return;
    }
    if (fwrite(p, 1, n, s->fp) != n) {
        fail(s);
    }
}

/* A cell that shows nothing in plain text: a space with no marks on it. */
static int blank(const struct layout_cell *c)
{
    return c->ch == ' ' && c->marks == NULL;
}

/* Writes one row to s: cells[0 .. n), then a newline. */
static void write_row(struct output *o, struct output_stream *s,
                      const struct layout_cell *cells, size_t n)
{
    struct look_cache cache;
    struct look now = plain_look; /* the look the terminal is in */
    size_t i;

    if (s->fp == NULL || s->failed) {
        return;
    }
    cache.o = o;
    cache.style = NULL;
    cache.valid = 0;

    /*
     * OP-144: a row of plain text ends at its last cell that shows.
     * OP-155: in color, a blank that shows a color counts.
     */
    while (n > 0 && blank(&cells[n - 1])
           && !(s->color
                && blank_shows(cached_look(&cache, cells[n - 1].style)))) {
        n--;
    }
    for (i = 0; i < n; i++) {
        const struct layout_cell *c = &cells[i];
        char buf[SGR_MAX > UTF8_MAX ? SGR_MAX : UTF8_MAX];

        if (s->color) {
            const struct look *want = cached_look(&cache, c->style);

            /*
             * A blank that shows no color in either look looks the same
             * in both, so it takes no code: words of one look keep it
             * across the blanks between them.
             */
            if (!same_look(&now, want)
                && !(blank(c) && !blank_shows(&now) && !blank_shows(want))) {
                put(s, buf, sgr(&now, want, buf));
                now = *want;
            }
        }
        /* The second column of a wide character prints nothing. */
        if (c->ch != RENDER_TAIL) {
            put(s, buf, utf8_encode(c->ch, buf));
        }
        if (c->marks != NULL) {
            put(s, c->marks, strlen(c->marks));
        }
    }
    /* No color reaches past the row, into a gap or the next line. */
    if (!is_plain(&now)) {
        char buf[SGR_MAX];

        put(s, buf, sgr(&now, &plain_look, buf));
    }
    put(s, "\n", 1);
}

static void on_row(void *ctx, const struct layout_cell *cells, size_t n)
{
    struct output *o = ctx;

    write_row(o, &o->term, cells, n);
    write_row(o, &o->file, cells, n);
}

/* ------------------------------------------------------------------ */
/* Pauses (OP-24, OP-64, OP-164).                                       */

/* Flushes s; a failure is reported once, as for a write. */
static void flush_stream(struct output_stream *s)
{
    if (!s->failed && fflush(s->fp) != 0) {
        fail(s);
    }
}

size_t output_prompt_rows(const struct layout_row *lines, size_t nlines,
                          int columns)
{
    size_t up = 0;
    size_t i;

    for (i = 0; i < nlines; i++) {
        size_t rows = 1;

        /*
         * A line the terminal wraps takes more rows. One exactly as wide as
         * the terminal takes one: the cursor waits at its last column.
         */
        if (columns > 0 && lines[i].n > 0) {
            rows = (lines[i].n - 1) / (size_t)columns + 1;
        }
        /* The cursor is on the last row of the last line. */
        up += i + 1 < nlines ? rows : rows - 1;
    }
    return up;
}

/*
 * Writes the prompt to s: each line's cells as they are, the blanks that
 * end it included, since the last line places the cursor (OP-164), and no
 * newline after the last line, where the cursor waits.
 */
static void write_prompt(struct output_stream *s,
                         const struct layout_row *lines, size_t nlines)
{
    size_t i;
    size_t c;

    for (i = 0; i < nlines; i++) {
        if (i > 0) {
            put(s, "\n", 1);
        }
        for (c = 0; c < lines[i].n; c++) {
            const struct layout_cell *cell = &lines[i].cells[c];
            char buf[UTF8_MAX];

            if (cell->ch != RENDER_TAIL) {
                put(s, buf, utf8_encode(cell->ch, buf));
            }
            if (cell->marks != NULL) {
                put(s, cell->marks, strlen(cell->marks));
            }
        }
    }
}

/*
 * OP-164: erases a prompt: back to the first column of its first row, then
 * everything to the end of the screen cleared (ESC [ J).
 */
static void erase_prompt(struct output_stream *s,
                         const struct layout_row *lines, size_t nlines)
{
    char buf[32];
    size_t up;

    if (nlines == 0) {
        return;
    }
    up = output_prompt_rows(lines, nlines, term_width(fileno(s->fp)));
    put(s, "\r", 1);
    if (up > 0) {
        put(s, buf, (size_t)snprintf(buf, sizeof buf, "\033[%zuA", up));
    }
    put(s, "\033[J", 3);
}

static void on_pause(void *ctx, const struct layout_row *lines,
                     size_t nlines)
{
    struct output *o = ctx;
    struct output_stream *s = &o->term;
    int key;

    /*
     * OP-24: a pause applies unless output is piped or redirected; OP-64:
     * --static skips it on a terminal too.
     */
    if (!o->pause || s->failed) {
        return;
    }
    if (o->tty == NULL || o->tty->fd < 0) {
        diag_warn("cannot pause without a terminal to read keys from; "
                  "skipping pauses");
        return;
    }
    /* The prompt goes to the terminal alone: the -o file never has it. */
    write_prompt(s, lines, nlines);
    flush_stream(s);
    /* Settled: the pause stops until Enter or Space is pressed. */
    key = term_tty_wait_key(o->tty, "\r\n ");
    /* After the key press, the prompt is erased (OP-24). */
    erase_prompt(s, lines, nlines);
    flush_stream(s);
    /* OP-74: Ctrl+C while paused ends the run at once with code 130. */
    if (key == TERM_INTERRUPTED) {
        diag_exit_interrupted();
    }
}

void output_open(struct output *o, FILE *fp, int color,
                 enum term_depth depth)
{
    o->term.fp = fp;
    o->term.name = NULL;
    o->term.color = color;
    o->term.failed = 0;
    o->file.fp = NULL;
    o->file.name = NULL;
    o->file.color = 0;
    o->file.failed = 0;
    o->depth = depth;
    o->pause = 0;
    o->tty = NULL;
}

void output_pauses(struct output *o, struct term_tty *tty, int static_mode)
{
    /*
     * OP-24: pauses apply when output is a terminal, -o or not. OP-64:
     * --static applies the rules of output that is not a terminal.
     */
    o->pause = term_is_tty(fileno(o->term.fp)) && !static_mode;
    o->tty = tty;
}

/* Whether input, a file name or "-" for standard input, is the file st. */
static int same_file(const struct stat *st, const char *input)
{
    struct stat in;
    int r;

    if (strcmp(input, "-") == 0) {
        r = fstat(STDIN_FILENO, &in);
    } else {
        r = stat(input, &in);
    }
    return r == 0 && in.st_dev == st->st_dev && in.st_ino == st->st_ino;
}

/* Reports that path cannot be written, as a runtime error (OP-154). */
static int cannot_write(const char *path, const char *reason)
{
    diag_error(DIAG_EXIT_RUNTIME, "cannot write %s: %s", path, reason);
    return 0;
}

int output_file(struct output *o, const char *path,
                const char *const *inputs, size_t ninputs)
{
    struct stat st;
    FILE *fp;
    size_t i;
    int fd;

    /*
     * OP-154: opened without emptying it first, so that an input file can
     * be left alone.
     */
    fd = open(path, O_WRONLY | O_CREAT | O_NOCTTY, 0666);
    if (fd < 0) {
        return cannot_write(path, strerror(errno));
    }
    if (fstat(fd, &st) != 0) {
        int e = errno;

        close(fd);
        return cannot_write(path, strerror(e));
    }
    /* Only a regular file is emptied, so only one could lose an input. */
    if (S_ISREG(st.st_mode)) {
        for (i = 0; i < ninputs; i++) {
            if (same_file(&st, inputs[i])) {
                close(fd);
                return cannot_write(path, "it is also an input file");
            }
        }
        /* OP-31: the file is overwritten. */
        if (ftruncate(fd, 0) != 0) {
            int e = errno;

            close(fd);
            return cannot_write(path, strerror(e));
        }
    }
    fp = fdopen(fd, "w");
    if (fp == NULL) {
        int e = errno;

        close(fd);
        return cannot_write(path, strerror(e));
    }
    o->file.fp = fp;
    o->file.name = path;
    o->file.color = 0; /* OP-31: never in color */
    o->file.failed = 0;
    return 1;
}

void output_sink(struct output *o, struct layout_sink *sink)
{
    sink->ctx = o;
    sink->row = on_row;
    sink->pause = on_pause;
}

int output_failed(const struct output *o)
{
    return o->term.failed && (o->file.fp == NULL || o->file.failed);
}

void output_flush(struct output *o)
{
    flush_stream(&o->term);
    if (o->file.fp != NULL) {
        flush_stream(&o->file);
    }
}

int output_close(struct output *o)
{
    flush_stream(&o->term);
    if (o->file.fp != NULL) {
        if (fclose(o->file.fp) != 0) {
            fail(&o->file);
        }
        o->file.fp = NULL;
    }
    return !o->term.failed && !o->file.failed;
}
