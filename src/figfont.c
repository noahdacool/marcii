/*
 * figfont: reading FIGfont (.flf) and TOIlet (.tlf) font files. See
 * figfont.h.
 */
#include "figfont.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wctype.h>

#include "diag.h"
#include "gen/standard_flf.h"
#include "utf8.h"

/*
 * The FIGcharacters every font starts with, in this order: the printable
 * ASCII characters, then the Deutsch ones (FIGfont standard, "REQUIRED
 * FIGCHARACTERS").
 */
#define ASCII_FIRST 32
#define ASCII_COUNT 95
#define REQUIRED_COUNT (ASCII_COUNT + 7)

static const uint32_t deutsch[7] = { 196, 214, 220, 228, 246, 252, 223 };

/* The largest Unicode code point. */
#define MAX_CODE 0x10FFFFu

/* A line of the file: its bytes, without the line end. */
struct line {
    const char *s;
    size_t len;
};

/* The file's bytes, read a line at a time. */
struct reader {
    const char *p;      /* the next byte to read */
    const char *end;    /* one past the last byte */
    unsigned long line; /* the number of the line read last, from 1 */
    unsigned long left; /* lines not read yet */
};

/* A glyph read, before the glyphs are sorted. */
struct pending {
    uint32_t code;
    size_t order; /* its place in the file, so the last of a code wins */
    const struct figfont_row *rows;
};

struct parser {
    struct reader r;
    const char *origin;     /* names the font in warnings */
    struct figfont *font;   /* the font being read, in its own arena */
    int comment_lines;      /* the header's Comment_Lines */
    struct pending *glyphs; /* every glyph read so far (malloc) */
    size_t count;
    size_t cap;
    uint32_t *buf;          /* a line's characters (malloc) */
    size_t buf_cap;
};

/*
 * Returns the end of the line that starts at p, and stores in *next where
 * the line after it starts. A line ends in LF, CR LF or CR, the three line
 * ends the standard names and FIGlet reads.
 */
static const char *line_end(const char *p, const char *end, const char **next)
{
    while (p < end && *p != '\n' && *p != '\r') {
        p++;
    }
    *next = p;
    if (p < end) {
        *next = p + 1;
        if (*p == '\r' && p + 1 < end && p[1] == '\n') {
            *next = p + 2;
        }
    }
    return p;
}

/* The number of lines in [p, end); a last line without a line end counts. */
static unsigned long count_lines(const char *p, const char *end)
{
    unsigned long n = 0;

    while (p < end) {
        line_end(p, end, &p);
        n++;
    }
    return n;
}

/* Reads the next line into *out. Returns 0, at the end, when there is none. */
static int next_line(struct reader *r, struct line *out)
{
    const char *next;

    if (r->left == 0) {
        return 0;
    }
    out->s = r->p;
    out->len = (size_t)(line_end(r->p, r->end, &next) - r->p);
    r->p = next;
    r->line++;
    r->left--;
    return 1;
}

/*
 * ASCII whitespace: what FIGlet 2.2.5, which runs in the C locale, removes
 * from the end of a row.
 */
static int is_space(uint32_t c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* Whether a line holds nothing but whitespace. */
static int is_blank(const struct line *line)
{
    size_t i;

    for (i = 0; i < line->len; i++) {
        if (!is_space((unsigned char)line->s[i])) {
            return 0;
        }
    }
    return 1;
}

/* Whether nothing but blank lines is left. */
static int rest_is_blank(const struct reader *r)
{
    struct reader copy = *r;
    struct line line;

    while (next_line(&copy, &line)) {
        if (!is_blank(&line)) {
            return 0;
        }
    }
    return 1;
}

/*
 * The character that starts s[0..len), len > 0, with its length in *n.
 * OP-76: the file is read as UTF-8, and a byte that does not start a
 * well-formed sequence is the Latin-1 character with its value. FIGfonts
 * predate UTF-8: the standard treats sub-characters as bytes of the
 * system's 8-bit character set and names Latin-1 as the usual one, so a
 * font with such bytes was most likely written in Latin-1. A byte of a
 * sequence cut short counts on its own, so each of its bytes becomes a
 * character.
 */
static uint32_t decode(const char *s, size_t len, size_t *n)
{
    uint32_t c = utf8_decode(s, len, n);

    if (c == UTF8_INVALID) {
        *n = 1;
        return (unsigned char)s[0];
    }
    return c;
}

/*
 * Decodes line into ps->buf, growing it as needed, and returns the number
 * of characters.
 */
static size_t decode_line(struct parser *ps, const struct line *line)
{
    size_t i = 0;
    size_t count = 0;

    /* A line never has more characters than bytes. */
    if (line->len > ps->buf_cap) {
        uint32_t *buf;

        if (line->len > SIZE_MAX / sizeof *buf) {
            diag_out_of_memory();
        }
        buf = realloc(ps->buf, line->len * sizeof *buf);
        if (buf == NULL) {
            diag_out_of_memory();
        }
        ps->buf = buf;
        ps->buf_cap = line->len;
    }
    while (i < line->len) {
        size_t n;

        ps->buf[count++] = decode(line->s + i, line->len - i, &n);
        i += n;
    }
    return count;
}

/*
 * The length of the row of n characters at c once its trailing whitespace,
 * then its endmarks, are removed, as FIGlet 2.2.5 reads rows (readfontchar
 * in figlet.c). The standard says a row ends in one or two endmarks; any
 * character can be one, and the whole run of it at the end of the row
 * goes. So a sub-character equal to the endmark, right before it, goes
 * too, in marcii as in FIGlet; the standard tells font authors to pick
 * another endmark for such a row.
 */
static size_t strip_row(const uint32_t *c, size_t n)
{
    uint32_t mark;

    while (n > 0 && is_space(c[n - 1])) {
        n--;
    }
    if (n == 0) {
        return 0;
    }
    mark = c[n - 1];
    while (n > 0 && c[n - 1] == mark) {
        n--;
    }
    return n;
}

/* Formats a message into a string from malloc. */
static char *format(const char *fmt, va_list ap)
{
    va_list probe;
    char *text;
    int n;

    va_copy(probe, ap);
    n = vsnprintf(NULL, 0, fmt, probe);
    va_end(probe);
    if (n < 0) {
        n = 0;
    }
    text = malloc((size_t)n + 1);
    if (text == NULL) {
        diag_out_of_memory();
    }
    if (vsnprintf(text, (size_t)n + 1, fmt, ap) < 0) {
        text[0] = '\0';
    }
    return text;
}

/*
 * OP-75: warns that the font cannot be used, and why:
 * "font file 'ORIGIN' is not usable: TEXT" (OP-73).
 */
static void refuse(const struct parser *ps, const char *fmt, ...)
    DIAG_PRINTF(2, 3);

static void refuse(const struct parser *ps, const char *fmt, ...)
{
    va_list ap;
    char *text;

    va_start(ap, fmt);
    text = format(fmt, ap);
    va_end(ap);
    diag_warn("font file '%s' is not usable: %s", ps->origin, text);
    free(text);
}

/*
 * OP-75: warns about a defect in a font that loads anyway:
 * "font file 'ORIGIN', line N: TEXT" (OP-73).
 */
static void complain(const struct parser *ps, unsigned long line,
                     const char *fmt, ...) DIAG_PRINTF(3, 4);

static void complain(const struct parser *ps, unsigned long line,
                     const char *fmt, ...)
{
    va_list ap;
    char *text;

    va_start(ap, fmt);
    text = format(fmt, ap);
    va_end(ap);
    diag_warn("font file '%s', line %lu: %s", ps->origin, line, text);
    free(text);
}

/*
 * Reads the next ps->font->height lines, which the caller made sure are
 * there, as the rows of the glyph for code. With keep 0 the lines are
 * skipped instead, for a code no character can have.
 */
static void read_glyph(struct parser *ps, uint32_t code, int keep)
{
    struct figfont *f = ps->font;
    struct figfont_row *rows;
    struct line line;
    int i;

    if (!keep) {
        for (i = 0; i < f->height; i++) {
            next_line(&ps->r, &line);
        }
        return;
    }
    rows = arena_calloc(&f->arena, (size_t)f->height, sizeof *rows);
    for (i = 0; i < f->height; i++) {
        size_t n;

        next_line(&ps->r, &line);
        /* Two steps: decode_line may move ps->buf. */
        n = decode_line(ps, &line);
        n = strip_row(ps->buf, n);
        rows[i].chars = arena_memdup(&f->arena, ps->buf, n * sizeof *ps->buf);
        rows[i].len = n;
    }
    if (ps->count == ps->cap) {
        size_t cap = ps->cap == 0 ? 128 : ps->cap * 2;
        struct pending *glyphs;

        if (cap > SIZE_MAX / sizeof *glyphs) {
            diag_out_of_memory();
        }
        glyphs = realloc(ps->glyphs, cap * sizeof *glyphs);
        if (glyphs == NULL) {
            diag_out_of_memory();
        }
        ps->glyphs = glyphs;
        ps->cap = cap;
    }
    ps->glyphs[ps->count].code = code;
    ps->glyphs[ps->count].order = ps->count;
    ps->glyphs[ps->count].rows = rows;
    ps->count++;
}

/* What scan_int found. */
enum { SCAN_NONE, SCAN_OK, SCAN_BIG };

/*
 * Reads a header number as sscanf's " %d" does, the way FIGlet reads the
 * header: whitespace, an optional sign, then decimal digits. Returns
 * SCAN_NONE, leaving *p and *value alone, when there is no number.
 * Otherwise moves *p past the number, stores it in *value, and returns
 * SCAN_OK, or SCAN_BIG when it does not fit in an int, with *value INT_MAX
 * or INT_MIN.
 */
static int scan_int(const char **p, const char *end, int *value)
{
    const char *s = *p;
    long long v = 0;
    int negative = 0;

    while (s < end && is_space((unsigned char)*s)) {
        s++;
    }
    if (s < end && (*s == '+' || *s == '-')) {
        negative = *s == '-';
        s++;
    }
    if (s >= end || *s < '0' || *s > '9') {
        return SCAN_NONE;
    }
    for (; s < end && *s >= '0' && *s <= '9'; s++) {
        /* Past INT_MAX the value only needs to stay too big. */
        if (v <= INT_MAX) {
            v = v * 10 + (*s - '0');
        }
    }
    *p = s;
    if (negative) {
        v = -v;
    }
    if (v > INT_MAX || v < INT_MIN) {
        *value = v > 0 ? INT_MAX : INT_MIN;
        return SCAN_BIG;
    }
    *value = (int)v;
    return SCAN_OK;
}

/* The value of the digit c in base, or -1 when c is not one. */
static int digit_value(char c, int base)
{
    int d;

    if (c >= '0' && c <= '9') {
        d = c - '0';
    } else if (c >= 'a' && c <= 'f') {
        d = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
        d = c - 'A' + 10;
    } else {
        return -1;
    }
    return d < base ? d : -1;
}

/*
 * Reads the code at the start of a code tag as FIGlet does, with sscanf's
 * "%li", which reads what strtol reads with base 0: whitespace, an
 * optional sign, then a decimal number, an octal one after a leading 0, or
 * a hexadecimal one after 0x or 0X (FIGfont standard, "CODE TAGGED
 * FIGCHARACTERS"). Anything after the number, usually the character's
 * name, is a comment. Returns 0 when the line does not start with a
 * number. Otherwise returns 1 and sets *usable: 1, with the code in *code,
 * when the code is a Unicode scalar value, the only codes an input
 * character can have; 0 for a negative code, a surrogate or one above
 * U+10FFFF (OP-75).
 */
static int scan_code(const struct line *line, uint32_t *code, int *usable)
{
    const char *s = line->s;
    const char *end = s + line->len;
    unsigned long v = 0;
    int negative = 0;
    int base = 10;

    while (s < end && is_space((unsigned char)*s)) {
        s++;
    }
    if (s < end && (*s == '+' || *s == '-')) {
        negative = *s == '-';
        s++;
    }
    if (s >= end || *s < '0' || *s > '9') {
        return 0;
    }
    if (*s == '0') {
        base = 8;
        if (end - s > 2 && (s[1] == 'x' || s[1] == 'X')
            && digit_value(s[2], 16) >= 0) {
            base = 16;
            s += 2;
        }
    }
    for (; s < end && digit_value(*s, base) >= 0; s++) {
        /* Past U+10FFFF the value only needs to stay too big. */
        if (v <= MAX_CODE) {
            v = v * (unsigned)base + (unsigned)digit_value(*s, base);
        }
    }
    *usable = v <= MAX_CODE && (!negative || v == 0)
              && !(v >= 0xD800 && v <= 0xDFFF);
    *code = *usable ? (uint32_t)v : 0;
    return 1;
}

/*
 * OP-77: whether c is a letter or a digit, in any script. ASCII is decided
 * here and the rest by iswalnum, in the UTF-8 locale that utf8_init_locale
 * sets (OP-71); without one, only ASCII letters and digits count.
 */
static int is_alnum(uint32_t c)
{
    if (c < 0x80) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')
               || (c >= 'a' && c <= 'z');
    }
    return iswalnum((wint_t)c) != 0;
}

/*
 * The description a comment line gives (OP-39, OP-77): the line, decoded
 * like the rest of the file (OP-76), as UTF-8 without the whitespace
 * around it, when it has a letter or a digit in it; "" otherwise, so that a
 * blank line or a row of "=" gives none. It stops at a NUL character,
 * which a C string cannot hold.
 */
static const char *describe(struct parser *ps, const struct line *line)
{
    size_t n = decode_line(ps, line);
    size_t first = 0;
    size_t len = 0;
    size_t i;
    int text = 0;
    char *out;

    for (i = 0; i < n; i++) {
        if (ps->buf[i] == 0) {
            n = i;
            break;
        }
        text = text || is_alnum(ps->buf[i]);
    }
    if (!text) {
        return "";
    }
    while (n > 0 && is_space(ps->buf[n - 1])) {
        n--;
    }
    while (first < n && is_space(ps->buf[first])) {
        first++;
    }
    out = arena_calloc(&ps->font->arena, n - first + 1, UTF8_MAX);
    for (i = first; i < n; i++) {
        len += utf8_encode(ps->buf[i], out + len);
    }
    out[len] = '\0';
    return out;
}

/* Orders glyphs by code, then by their place in the file. */
static int compare_pending(const void *a, const void *b)
{
    const struct pending *x = a;
    const struct pending *y = b;

    if (x->code != y->code) {
        return x->code < y->code ? -1 : 1;
    }
    return x->order < y->order ? -1 : x->order > y->order;
}

/*
 * Sorts the glyphs read into the font's table, keeping the last of each
 * code: "If two or more FIGcharacters have the same character code, the
 * last one in the FIGfont is the one used" (FIGfont standard).
 */
static void build_table(struct parser *ps)
{
    struct figfont *f = ps->font;
    struct figfont_glyph *glyphs;
    size_t n = 0;
    size_t i;

    if (ps->count > 0) {
        qsort(ps->glyphs, ps->count, sizeof *ps->glyphs, compare_pending);
    }
    glyphs = arena_calloc(&f->arena, ps->count, sizeof *glyphs);
    for (i = 0; i < ps->count; i++) {
        if (i + 1 < ps->count
            && ps->glyphs[i + 1].code == ps->glyphs[i].code) {
            continue;
        }
        glyphs[n].code = ps->glyphs[i].code;
        glyphs[n].rows = ps->glyphs[i].rows;
        n++;
    }
    f->glyphs = glyphs;
    f->glyph_count = n;
}

/*
 * OP-75: checks a header value against its legal range (FIGfont standard,
 * "THE HEADER LINE" and "INTERPRETATION OF LAYOUT PARAMETERS"). Refuses
 * the font and returns 0 when it is outside; hi INT_MAX means no limit.
 */
static int in_range(const struct parser *ps, const char *field, int value,
                    int lo, int hi)
{
    if (value >= lo && value <= hi) {
        return 1;
    }
    if (hi == INT_MAX) {
        refuse(ps, "its header gives %s %d, but it must be %d or more",
               field, value, lo);
    } else {
        refuse(ps, "its header gives %s %d, but it must be from %d to %d",
               field, value, lo, hi);
    }
    return 0;
}

/*
 * Reads the header line (FIGfont standard, "THE HEADER LINE"):
 *
 *     flf2a$ 6 5 16 15 11 0 24463 229
 *
 * the signature flf2a or tlf2a, the hardblank right after it, then Height,
 * Baseline, Max_Length, Old_Layout, Comment_Lines and, optionally,
 * Print_Direction, Full_Layout and Codetag_Count. Like FIGlet, marcii
 * ignores the "a", which the standard keeps for later versions, and
 * anything after the last number. Returns 0, after a warning, when the
 * font cannot be used (OP-75).
 */
static int read_header(struct parser *ps)
{
    static const char *const names[5] = {
        "Height", "Baseline", "Max_Length", "Old_Layout", "Comment_Lines",
    };
    struct figfont *f = ps->font;
    struct line line;
    const char *p;
    const char *end;
    int values[5];
    size_t n;
    int i;

    if (!next_line(&ps->r, &line) || line.len < 4
        || (memcmp(line.s, "flf2", 4) != 0
            && memcmp(line.s, "tlf2", 4) != 0)) {
        refuse(ps, "it does not start with flf2a or tlf2a, so it is not a "
               "FIGfont or TOIlet font");
        return 0;
    }
    f->format = line.s[0] == 't' ? FIGFONT_TLF : FIGFONT_FLF;
    p = line.s + 4;
    end = line.s + line.len;
    /* The "a", then the hardblank: one character each (OP-76). */
    for (i = 0; i < 2; i++) {
        if (p == end) {
            refuse(ps, "its header has no hardblank");
            return 0;
        }
        f->hardblank = decode(p, (size_t)(end - p), &n);
        p += n;
    }
    for (i = 0; i < 5; i++) {
        if (scan_int(&p, end, &values[i]) == SCAN_NONE) {
            refuse(ps, "its header has no %s", names[i]);
            return 0;
        }
    }
    f->height = values[0];
    f->baseline = values[1];
    f->max_length = values[2];
    f->old_layout = values[3];
    ps->comment_lines = values[4];
    if (!in_range(ps, names[0], f->height, 1, INT_MAX)
        || !in_range(ps, names[3], f->old_layout, -1, 63)
        || !in_range(ps, names[4], ps->comment_lines, 0, INT_MAX)) {
        return 0;
    }

    /* The optional values end at the first one missing, as in sscanf. */
    f->print_direction = 0;
    f->full_layout = -1;
    f->codetag_count = -1;
    if (scan_int(&p, end, &f->print_direction) == SCAN_NONE) {
        return 1;
    }
    if (!in_range(ps, "Print_Direction", f->print_direction, 0, 1)) {
        return 0;
    }
    if (scan_int(&p, end, &f->full_layout) == SCAN_NONE) {
        return 1;
    }
    if (!in_range(ps, "Full_Layout", f->full_layout, 0, 32767)) {
        return 0;
    }
    scan_int(&p, end, &f->codetag_count);
    return 1;
}

/* Frees what reading used besides the font. */
static void parser_free(struct parser *ps)
{
    free(ps->glyphs);
    free(ps->buf);
    ps->glyphs = NULL;
    ps->buf = NULL;
}

/* After a warning: frees the font being read, and returns NULL. */
static struct figfont *give_up(struct parser *ps)
{
    figfont_free(ps->font);
    ps->font = NULL;
    parser_free(ps);
    return NULL;
}

/* Whether a glyph's worth of lines is left. */
static int glyph_left(const struct parser *ps)
{
    return ps->r.left >= (unsigned long)ps->font->height;
}

struct figfont *figfont_parse(const char *data, size_t len, const char *name,
                              const char *origin)
{
    struct parser ps;
    struct figfont *f;
    struct arena a;
    struct line line;
    int i;

    memset(&ps, 0, sizeof ps);
    ps.origin = origin;
    ps.r.p = data;
    ps.r.end = data + len;
    ps.r.left = count_lines(data, data + len);

    /* OP-01: zipped fonts are not supported. A zip archive starts so. */
    if (len >= 4 && memcmp(data, "PK\003\004", 4) == 0) {
        refuse(&ps, "it is zipped, and marcii does not read zipped fonts");
        return NULL;
    }

    arena_init(&a);
    f = arena_calloc(&a, 1, sizeof *f);
    /* From here on the font's memory comes from f->arena. */
    f->arena = a;
    f->name = arena_strdup(&f->arena, name);
    f->description = "";
    ps.font = f;

    if (!read_header(&ps)) {
        return give_up(&ps);
    }

    /*
     * The comment lines. OP-77: the first with a letter or a digit in it is
     * the description (OP-39); a description is never "", so "" means none
     * yet.
     */
    if (ps.r.left < (unsigned long)ps.comment_lines) {
        refuse(&ps, "it ends inside its comments, which its header says "
               "take %d lines", ps.comment_lines);
        return give_up(&ps);
    }
    for (i = 0; i < ps.comment_lines; i++) {
        next_line(&ps.r, &line);
        if (f->description[0] == '\0') {
            f->description = describe(&ps, &line);
        }
    }
    if (!glyph_left(&ps)) {
        refuse(&ps, "it ends before its first character is complete");
        return give_up(&ps);
    }

    /*
     * OP-25 lines fonts up on their baselines, so the baseline must be a
     * row of the glyph. FIGlet ignores the value and real fonts get it
     * wrong, so it is moved into range instead of refused (OP-75).
     */
    if (f->baseline < 1 || f->baseline > f->height) {
        int fixed = f->baseline < 1 ? 1 : f->height;

        complain(&ps, 1, "Baseline %d is outside 1 to %d; using %d",
                 f->baseline, f->height, fixed);
        f->baseline = fixed;
    }

    /* The required characters, in their order, without code tags. */
    for (i = 0; i < REQUIRED_COUNT; i++) {
        uint32_t code = i < ASCII_COUNT ? (uint32_t)(ASCII_FIRST + i)
                                        : deutsch[i - ASCII_COUNT];

        if (!glyph_left(&ps)) {
            /*
             * OP-75: as in FIGlet, a font may end after any complete
             * character; many leave out the Deutsch ones.
             */
            if (!rest_is_blank(&ps.r)) {
                complain(&ps, ps.r.line + 1, "the file ends inside a "
                         "character, which is left out");
            }
            goto done;
        }
        read_glyph(&ps, code, 1);
    }

    /* The code-tagged characters, to the end of the file. */
    while (next_line(&ps.r, &line)) {
        unsigned long tag_line = ps.r.line;
        uint32_t code;
        int usable;

        /* OP-75: skipped, as TOIlet does; a few fonts have them. */
        if (is_blank(&line)) {
            continue;
        }
        /* OP-75: FIGlet stops reading here too. */
        if (!scan_code(&line, &code, &usable)) {
            complain(&ps, tag_line, "this line is not a code tag, so it "
                     "and the rest of the file are ignored");
            break;
        }
        if (!glyph_left(&ps)) {
            complain(&ps, tag_line, "the file ends inside a character, "
                     "which is left out");
            break;
        }
        read_glyph(&ps, code, usable);
        f->codetags_read++;
    }

done:
    build_table(&ps);
    parser_free(&ps);
    return f;
}

struct figfont *figfont_load(const char *path, const char *name)
{
    struct figfont *f;
    struct stat st;
    FILE *fp;
    char *buf = NULL;
    size_t len = 0;
    size_t cap;

    errno = 0;
    fp = fopen(path, "rb");
    if (fp == NULL) {
        diag_warn("cannot read font file '%s': %s", path,
                  strerror(errno != 0 ? errno : EIO));
        return NULL;
    }
    if (fstat(fileno(fp), &st) != 0) {
        diag_warn("cannot read font file '%s': %s", path, strerror(errno));
        fclose(fp);
        return NULL;
    }
    /* Not a FIFO or a device, which could be read forever. */
    if (!S_ISREG(st.st_mode)) {
        diag_warn("cannot read font file '%s': it is not a regular file",
                  path);
        fclose(fp);
        return NULL;
    }
    /* The size is only a hint: the file may change while it is read. */
    cap = 4096;
    if (st.st_size > 0 && (unsigned long long)st.st_size < SIZE_MAX / 4) {
        cap = (size_t)st.st_size + 1;
    }
    for (;;) {
        size_t got;

        if (buf == NULL || len == cap) {
            char *p;

            if (buf != NULL) {
                if (cap > SIZE_MAX / 2) {
                    diag_out_of_memory();
                }
                cap *= 2;
            }
            p = realloc(buf, cap);
            if (p == NULL) {
                diag_out_of_memory();
            }
            buf = p;
        }
        errno = 0;
        got = fread(buf + len, 1, cap - len, fp);
        len += got;
        if (got == 0) {
            break;
        }
    }
    if (ferror(fp)) {
        diag_warn("cannot read font file '%s': %s", path,
                  strerror(errno != 0 ? errno : EIO));
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    f = figfont_parse(buf, len, name, path);
    free(buf);
    return f;
}

struct figfont *figfont_standard(void)
{
    struct figfont *f = figfont_parse((const char *)standard_flf,
                                      standard_flf_len, "Standard",
                                      "standard.flf (built in)");

    /* OP-05: the font of last resort cannot be missing. */
    if (f == NULL) {
        diag_fatal(DIAG_EXIT_RUNTIME, "the built-in Standard font is "
                   "damaged");
    }
    return f;
}

const struct figfont_glyph *figfont_glyph(const struct figfont *f,
                                          uint32_t code)
{
    size_t lo = 0;
    size_t hi = f->glyph_count;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;

        if (f->glyphs[mid].code == code) {
            return &f->glyphs[mid];
        }
        if (f->glyphs[mid].code < code) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

void figfont_free(struct figfont *f)
{
    struct arena a;

    if (f == NULL) {
        return;
    }
    /* f lives in its own arena, so the arena is copied out first. */
    a = f->arena;
    arena_free(&a);
}
