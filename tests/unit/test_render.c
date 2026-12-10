/*
 * Unit tests for src/render.c: the missing-glyph order (SPEC.md § Fonts;
 * OP-03, OP-22, OP-72, OP-123, OP-124).
 *
 * The fonts are made in memory, one row high, with exactly the glyphs a
 * case names, so a case decides which characters each font has. A case
 * renders a text through a chain of them, in a child process so that its
 * warnings are its own, and compares a dump of the picks, and stderr, with
 * what it expects. Each pick is written as the character, ">" and the font
 * that draws it, with ":" and the glyph's character when the font draws
 * the other case:
 *
 *     a>Upper:A  1>Digits  €>gap(Upper)  \xFF>gap(Upper)
 *
 * gap(F) is a gap as wide as font F's space glyph, and gap(1 column) a gap
 * with no space glyph anywhere (OP-124).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena.h"
#include "diag.h"
#include "figfont.h"
#include "render.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* Whether utf8_init_locale found a UTF-8 locale (OP-71). */
static int utf8_locale;

/* ------------------------------------------------------------------ */
/* Fonts made in memory.                                                */

/* The code points of the UTF-8 text s, into codes; returns how many. */
static size_t decode_all(const char *s, uint32_t *codes, size_t max)
{
    size_t len = strlen(s);
    size_t i = 0;
    size_t n = 0;

    while (i < len && n < max) {
        size_t k;

        codes[n++] = utf8_decode(s + i, len - i, &k);
        i += k;
    }
    return n;
}

struct spec {
    uint32_t code;
    int empty;
};

static int compare_spec(const void *a, const void *b)
{
    const struct spec *x = a;
    const struct spec *y = b;

    return x->code < y->code ? -1 : x->code > y->code;
}

/*
 * A font named name, one row high, with a glyph for each character of has,
 * drawn as that character, and an empty glyph, with no sub-characters in
 * its row, for each character of empty (OP-123).
 */
static struct figfont *make_font(const char *name, const char *has,
                                 const char *empty)
{
    struct spec specs[128];
    uint32_t codes[64];
    struct figfont_glyph *glyphs;
    struct figfont *f;
    struct arena a;
    size_t n = 0;
    size_t k;
    size_t i;

    k = decode_all(has, codes, 64);
    for (i = 0; i < k; i++) {
        specs[n].code = codes[i];
        specs[n++].empty = 0;
    }
    k = decode_all(empty != NULL ? empty : "", codes, 64);
    for (i = 0; i < k; i++) {
        specs[n].code = codes[i];
        specs[n++].empty = 1;
    }
    qsort(specs, n, sizeof specs[0], compare_spec);

    arena_init(&a);
    f = arena_calloc(&a, 1, sizeof *f);
    f->arena = a;
    f->name = arena_strdup(&f->arena, name);
    f->format = FIGFONT_FLF;
    f->hardblank = '$';
    f->height = 1;
    f->baseline = 1;
    f->old_layout = 0;
    f->full_layout = -1;
    f->codetag_count = -1;
    f->description = "";
    glyphs = arena_calloc(&f->arena, n, sizeof *glyphs);
    for (i = 0; i < n; i++) {
        struct figfont_row *row = arena_calloc(&f->arena, 1, sizeof *row);

        if (!specs[i].empty) {
            row->chars = arena_memdup(&f->arena, &specs[i].code,
                                      sizeof specs[i].code);
            row->len = 1;
        }
        glyphs[i].code = specs[i].code;
        glyphs[i].rows = row;
    }
    f->glyphs = glyphs;
    f->glyph_count = n;
    return f;
}

/* ------------------------------------------------------------------ */
/* Dumping picks.                                                       */

struct out {
    char s[2048];
    size_t len;
};

static void add(struct out *o, const char *fmt, ...) UNIT_PRINTF(2, 3);

static void add(struct out *o, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(o->s + o->len, sizeof o->s - o->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof o->s - o->len) {
        fputs("test_render: dump too long\n", stderr);
        exit(2);
    }
    o->len += (size_t)n;
}

/* The character c in UTF-8. */
static void add_char(struct out *o, uint32_t c)
{
    char buf[UTF8_MAX + 1];

    buf[utf8_encode(c, buf)] = '\0';
    add(o, "%s", buf);
}

/* Writes the picks for text, as the header shows them. */
static void dump(struct out *o, const struct render_chain *chain,
                 const char *text, const struct render_pick *picks,
                 size_t count)
{
    size_t len = strlen(text);
    size_t i = 0;
    size_t p;

    for (p = 0; p < count; p++) {
        const struct render_pick *k = &picks[p];
        const struct figfont *f = render_font(chain, k->font);
        size_t n;
        uint32_t c = utf8_decode(text + i, len - i, &n);
        size_t j;

        if (p > 0) {
            add(o, "  ");
        }
        if (c == UTF8_INVALID) {
            for (j = 0; j < n; j++) {
                add(o, "\\x%02X", (unsigned)(unsigned char)text[i + j]);
            }
        } else {
            add_char(o, c);
        }
        i += n;
        if (k->gap) {
            if (k->glyph == NULL) {
                add(o, ">gap(1 column)");
            } else {
                add(o, ">gap(%s)", f->name);
            }
            continue;
        }
        add(o, ">%s", f->name);
        if (k->glyph->code != c) {
            add(o, ":");
            add_char(o, k->glyph->code);
        }
    }
    if (i != len) {
        add(o, "  (picks for %zu of %zu bytes)", i, len);
    }
}

/* ------------------------------------------------------------------ */
/* Cases.                                                               */

struct run {
    const struct render_chain *chain;
    const char *text;
};

static int render_child(void *arg)
{
    const struct run *r = arg;
    struct render_pick *picks;
    struct arena a;
    struct out o;
    size_t count;

    arena_init(&a);
    count = render_picks(r->chain, r->text, strlen(r->text), &a, &picks);
    o.len = 0;
    o.s[0] = '\0';
    dump(&o, r->chain, r->text, picks, count);
    printf("%s\n", o.s);
    arena_free(&a);
    return diag_finish();
}

/*
 * Renders text through fonts[0..count) and the default font def, and
 * checks the dump and the warnings, err: the lines after "marcii:
 * warning: ", one per line.
 */
static void expect(const char *name, struct figfont *const *fonts,
                   size_t count, struct figfont *def, const char *text,
                   const char *want, const char *const *warnings)
{
    struct render_chain chain;
    struct unit_child c;
    struct run r;
    char want_out[2048];
    char want_err[2048];
    size_t len = 0;
    int ok;

    chain.fonts = (const struct figfont *const *)fonts;
    chain.count = count;
    chain.default_font = def;
    r.chain = &chain;
    r.text = text;
    snprintf(want_out, sizeof want_out, "%s\n", want);
    want_err[0] = '\0';
    for (; warnings != NULL && *warnings != NULL; warnings++) {
        len += (size_t)snprintf(want_err + len, sizeof want_err - len,
                                "marcii: warning: %s\n", *warnings);
    }
    unit_run(&c, render_child, &r, 0);
    ok = c.status == 0 && strcmp(c.out, want_out) == 0
         && strcmp(c.err, want_err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("picks     ", c.out);
        unit_detail_string("want picks", want_out);
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", want_err);
    }
    unit_child_free(&c);
}

#define FONTS(...) ((struct figfont *const[]){ __VA_ARGS__ })
#define WARN(...) ((const char *const[]){ __VA_ARGS__, NULL })
#define NO_WARNINGS ((const char *const *)NULL)

static const char lower[] = " abcdefghijklmnopqrstuvwxyz";
static const char upper[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";

static void test_order(void)
{
    struct figfont *up = make_font("Upper", upper, NULL);
    struct figfont *low = make_font("Lower", lower, NULL);
    struct figfont *dig = make_font("Digits", " 0123456789", NULL);
    struct figfont *x = make_font("X", " x", NULL);
    struct figfont *y = make_font("Y", " y", NULL);
    struct figfont *z = make_font("Z", " yz", NULL);
    struct figfont *d = make_font("D", " xyw", NULL);

    expect("OP-03, step 1: the current font draws the characters it has",
           FONTS(low, up), 2, dig, "ab", "a>Lower  b>Lower", NO_WARNINGS);
    expect("OP-03, step 2: a lowercase letter the font lacks is drawn as "
           "the same font's capital",
           FONTS(up), 1, low, "ab", "a>Upper:A  b>Upper:B", NO_WARNINGS);
    expect("OP-03, step 2: a capital the font lacks is drawn as the same "
           "font's lowercase letter",
           FONTS(low), 1, up, "AB", "A>Lower:a  B>Lower:b", NO_WARNINGS);
    expect("OP-03, steps 2 and 3: the other case in one font comes before "
           "the next font of the list",
           FONTS(up, low), 2, dig, "a", "a>Upper:A", NO_WARNINGS);
    expect("OP-03, step 2: only letters have another case, so a digit goes "
           "on to the next font",
           FONTS(low, dig), 2, up, "a1", "a>Lower  1>Digits", NO_WARNINGS);
    expect("OP-03, step 3: the later fonts of the list are tried in order",
           FONTS(x, y, z), 3, d, "xyz", "x>X  y>Y  z>Z", NO_WARNINGS);
    expect("OP-03, step 4: the default font comes after the whole list",
           FONTS(x, y), 2, d, "xyw", "x>X  y>Y  w>D", NO_WARNINGS);
    expect("OP-03, step 4: with no font of the list loaded, the default "
           "font is the current font",
           FONTS(NULL), 0, up, "a", "a>Upper:A", NO_WARNINGS);

    figfont_free(up);
    figfont_free(low);
    figfont_free(dig);
    figfont_free(x);
    figfont_free(y);
    figfont_free(z);
    figfont_free(d);
}

static void test_letters_beyond_ascii(void)
{
    struct figfont *acc = make_font("Accents", " \xC3\x89\xC3\x80", NULL);
    struct figfont *low = make_font("Lower", lower, NULL);

    if (!utf8_locale) {
        unit_skip(&u, "OP-03, step 2: letters beyond ASCII have another "
                  "case too", "no UTF-8 locale");
    } else {
        /* é and à, drawn as É and À. */
        expect("OP-03, step 2: letters beyond ASCII have another case too",
               FONTS(acc), 1, low, "\xC3\xA9\xC3\xA0",
               "\xC3\xA9>Accents:\xC3\x89  \xC3\xA0>Accents:\xC3\x80",
               NO_WARNINGS);
    }
    figfont_free(acc);
    figfont_free(low);
}

static void test_gaps(void)
{
    struct figfont *x = make_font("X", " x", NULL);
    struct figfont *y = make_font("Y", " y", NULL);
    struct figfont *bare = make_font("Bare", "x", NULL);
    struct figfont *bare_y = make_font("BareY", "y", NULL);
    struct figfont *up = make_font("Upper", upper, NULL);

    /* € is U+20AC, £ U+00A3. */
    expect("OP-03, step 5: a character no font has leaves a gap the width "
           "of the current font's space, with a warning",
           FONTS(x), 1, y, "x\xE2\x82\xAC",
           "x>X  \xE2\x82\xAC>gap(X)",
           WARN("no font has a glyph for '\xE2\x82\xAC' (U+20AC); leaving "
                "a gap"));
    expect("OP-03, step 5: with no font of the list loaded, the gap is the "
           "default font's space",
           FONTS(NULL), 0, up, "\xE2\x82\xAC", "\xE2\x82\xAC>gap(Upper)",
           WARN("no font has a glyph for '\xE2\x82\xAC' (U+20AC); leaving "
                "a gap"));
    expect("OP-124: each missing character gives one warning, however "
           "often it comes",
           FONTS(x), 1, y, "\xE2\x82\xAC\xC2\xA3\xE2\x82\xAC\xC2\xA3",
           "\xE2\x82\xAC>gap(X)  \xC2\xA3>gap(X)  \xE2\x82\xAC>gap(X)  "
           "\xC2\xA3>gap(X)",
           WARN("no font has a glyph for '\xE2\x82\xAC' (U+20AC); leaving "
                "a gap",
                "no font has a glyph for '\xC2\xA3' (U+00A3); leaving a "
                "gap"));
    expect("OP-124: when the current font has no space, the gap takes the "
           "space the chain draws",
           FONTS(bare), 1, y, "\xE2\x82\xAC", "\xE2\x82\xAC>gap(Y)",
           WARN("no font has a glyph for '\xE2\x82\xAC' (U+20AC); leaving "
                "a gap"));
    expect("OP-124: with no space in any font, the gap is one column wide",
           FONTS(bare), 1, bare_y, "x\xE2\x82\xAC",
           "x>Bare  \xE2\x82\xAC>gap(1 column)",
           WARN("no font has a glyph for '\xE2\x82\xAC' (U+20AC); leaving "
                "a gap"));
    /* BEL, and U+0301, a combining acute accent, which takes no column. */
    expect("OP-03, step 5: a character that cannot be printed is named by "
           "its code point",
           FONTS(x), 1, y, "\a\xCC\x81", "\a>gap(X)  \xCC\x81>gap(X)",
           WARN("no font has a glyph for U+0007; leaving a gap",
                "no font has a glyph for U+0301; leaving a gap"));

    figfont_free(x);
    figfont_free(y);
    figfont_free(bare);
    figfont_free(bare_y);
    figfont_free(up);
}

static void test_empty_glyphs(void)
{
    struct figfont *hollow = make_font("Hollow", " ", "x");
    struct figfont *hollow_cap = make_font("HollowCap", " ", "A");
    struct figfont *x = make_font("X", " x", NULL);
    struct figfont *low = make_font("Lower", lower, NULL);
    struct figfont *d = make_font("D", " ", NULL);

    expect("OP-123: an empty FIGcharacter counts as missing, so the next "
           "font draws the character",
           FONTS(hollow, x), 2, d, "x", "x>X", NO_WARNINGS);
    expect("OP-123: an empty glyph for the other case is missing too",
           FONTS(hollow_cap, low), 2, d, "a", "a>Lower", NO_WARNINGS);
    expect("OP-123: a character whose only glyphs are empty leaves a gap",
           FONTS(hollow), 1, d, "x", "x>gap(Hollow)",
           WARN("no font has a glyph for 'x' (U+0078); leaving a gap"));

    figfont_free(hollow);
    figfont_free(hollow_cap);
    figfont_free(x);
    figfont_free(low);
    figfont_free(d);
}

static void test_invalid_bytes(void)
{
    struct figfont *low = make_font("Lower", lower, NULL);
    struct figfont *up = make_font("Upper", upper, NULL);

    /*
     * E2 82 is € cut short: one gap (OP-72). FF can never start a
     * character, and C3 at the end is cut short: a gap each.
     */
    expect("OP-22, OP-72: bytes that are not UTF-8 leave one gap per "
           "maximal subpart, with a warning",
           FONTS(low), 1, up, "a\xE2\x82" "b\xFF\xC3",
           "a>Lower  \\xE2\\x82>gap(Lower)  b>Lower  \\xFF>gap(Lower)  "
           "\\xC3>gap(Lower)",
           WARN("the bytes E2 82 are not valid UTF-8; leaving a gap",
                "the byte FF is not valid UTF-8; leaving a gap",
                "the byte C3 is not valid UTF-8; leaving a gap"));
    figfont_free(low);
    figfont_free(up);
}

static void test_standard(void)
{
    struct figfont *standard = figfont_standard();

    /*
     * The built-in Standard font has ASCII, Latin-1 and Latin Extended-A,
     * so ä (U+00E4), but no € (U+20AC).
     */
    expect("OP-03, OP-05: with the built-in Standard font as the default, "
           "a character it lacks leaves a gap",
           FONTS(NULL), 0, standard, "A\xC3\xA4\xE2\x82\xAC",
           "A>Standard  \xC3\xA4>Standard  \xE2\x82\xAC>gap(Standard)",
           WARN("no font has a glyph for '\xE2\x82\xAC' (U+20AC); leaving "
                "a gap"));
    figfont_free(standard);
}

static void test_one_font(void)
{
    struct figfont *up = make_font("Upper", upper, NULL);
    struct figfont *hollow = make_font("Hollow", " ", "x");
    const struct figfont_glyph *a = render_glyph(up, 'a');
    const struct figfont_glyph *one = render_glyph(up, '1');
    struct figfont *list[1];
    struct render_chain chain;

    unit_check(&u, a != NULL && a->code == 'A' && one == NULL
                   && render_glyph(hollow, 'x') == NULL
                   && render_glyph(hollow, ' ') != NULL,
               "OP-03, steps 1 and 2: render_glyph looks in one font only");

    list[0] = up;
    chain.fonts = (const struct figfont *const *)list;
    chain.count = 1;
    chain.default_font = hollow;
    unit_check(&u, render_font(&chain, 0) == up
                   && render_font(&chain, 1) == hollow
                   && render_font(&chain, 2) == NULL,
               "OP-03, step 4: the default font is numbered after the list");
    figfont_free(up);
    figfont_free(hollow);
}

int main(void)
{
    utf8_locale = utf8_init_locale();
    unit_begin(&u, "render");
    test_order();
    test_letters_beyond_ascii();
    test_gaps();
    test_empty_glyphs();
    test_invalid_bytes();
    test_standard();
    test_one_font();
    diag_finish();
    return unit_end(&u);
}
