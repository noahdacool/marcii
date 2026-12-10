/*
 * Unit tests for src/smush.c: the layout modes and smushing rules, and
 * drawing one string in one font (SPEC.md § Fonts; OP-04, OP-48), with
 * OP-110 (right-to-left fonts), OP-111 (glyph rows of different widths)
 * and OP-112 (fonts without Full_Layout). tests/figlet_render.sh checks
 * the same code against figlet, on every font of FIGlet 2.2.5.
 *
 * Each case builds a small font from text (build_font), draws a string in
 * it, and compares the figure, one line per row with hardblanks shown as
 * the $ they are in the font, with what the case expects.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena.h"
#include "diag.h"
#include "figfont.h"
#include "smush.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* --- Building fonts ------------------------------------------------------ */

/* A growing string from malloc. */
struct text {
    char *s;
    size_t len;
    size_t cap;
};

static void text_add(struct text *t, const char *fmt, ...)
    UNIT_PRINTF(2, 3);

static void text_add(struct text *t, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        perror("test_smush: vsnprintf");
        exit(2);
    }
    if (t->len + (size_t)n + 1 > t->cap) {
        size_t cap = (t->len + (size_t)n + 1) * 2;
        char *s = realloc(t->s, cap);

        if (s == NULL) {
            perror("test_smush: realloc");
            exit(2);
        }
        t->s = s;
        t->cap = cap;
    }
    va_start(ap, fmt);
    vsnprintf(t->s + t->len, t->cap - t->len, fmt, ap);
    va_end(ap);
    t->len += (size_t)n;
}

/* A glyph of a test font: its code, and its rows joined by newlines. */
struct tglyph {
    uint32_t code;
    const char *rows;
};

/*
 * A font of the given height, with "$" as its hardblank. layout is the
 * header after Max_Length: "Old_Layout Comment_Lines", then optionally
 * " Print_Direction" and " Full_Layout"; Comment_Lines must be 0. The 102
 * required characters are empty; glyphs, ended by one with rows NULL, are
 * code-tagged characters, which replace a required one with the same code.
 */
static struct figfont *build_font(int height, const char *layout,
                                  const struct tglyph *glyphs)
{
    struct text t = { NULL, 0, 0 };
    struct figfont *f;
    int i;
    int r;

    text_add(&t, "flf2a$ %d %d 20 %s\n", height, height, layout);
    for (i = 0; i < 102; i++) {
        for (r = 0; r < height; r++) {
            text_add(&t, r == height - 1 ? "@@\n" : "@\n");
        }
    }
    for (; glyphs->rows != NULL; glyphs++) {
        const char *p = glyphs->rows;

        text_add(&t, "%lu\n", (unsigned long)glyphs->code);
        for (r = 0; r < height; r++) {
            const char *end = strchr(p, '\n');
            size_t n = end != NULL ? (size_t)(end - p) : strlen(p);

            text_add(&t, "%.*s%s\n", (int)n, p,
                     r == height - 1 ? "@@" : "@");
            p += end != NULL ? n + 1 : n;
        }
    }
    f = figfont_parse(t.s, t.len, "Test", "test.flf");
    free(t.s);
    if (f == NULL) {
        fprintf(stderr, "test_smush: a test font does not load\n");
        exit(2);
    }
    return f;
}

/* --- Drawing ------------------------------------------------------------- */

/*
 * Draws s, UTF-8, in f with layout, and returns the figure from malloc:
 * each row and a newline, hardblanks as they are. When the font lacks a
 * character, returns "stopped at N", N its place in s.
 */
static char *draw(const struct figfont *f, enum smush_layout layout,
                  const char *s)
{
    struct smush_figure fig;
    struct arena a;
    struct text t = { NULL, 0, 0 };
    uint32_t *chars = malloc((strlen(s) + 1) * sizeof *chars);
    size_t n = 0;
    size_t i = 0;
    size_t added;
    size_t k;
    int r;

    if (chars == NULL) {
        perror("test_smush: malloc");
        exit(2);
    }
    while (s[i] != '\0') {
        size_t len;

        chars[n++] = utf8_decode(s + i, strlen(s + i), &len);
        i += len;
    }
    arena_init(&a);
    smush_begin(&fig, f, layout, &a);
    added = smush_add_chars(&fig, chars, n);
    text_add(&t, "%s", "");
    if (added < n) {
        text_add(&t, "stopped at %zu", added);
    } else {
        for (r = 0; r < fig.height; r++) {
            const uint32_t *row = smush_row(&fig, r);

            for (k = 0; k < fig.width; k++) {
                char buf[UTF8_MAX + 1];

                buf[utf8_encode(row[k], buf)] = '\0';
                text_add(&t, "%s", buf);
            }
            text_add(&t, "\n");
        }
    }
    arena_free(&a);
    free(chars);
    return t.s;
}

/* Checks that s drawn in f with layout gives want. */
static void expect(const char *name, const struct figfont *f,
                   enum smush_layout layout, const char *s, const char *want)
{
    char *got = draw(f, layout, s);

    unit_check_string(&u, got, want, name);
    free(got);
}

/* --- Layouts ------------------------------------------------------------- */

/* Header tails (see build_font) for each default layout, without rules. */
#define FULL_FONT "-1 0 0 0"
#define KERN_FONT "0 0 0 64"
#define UNIVERSAL_FONT "0 0 0 128"

static void test_full(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', " a " }, { 'b', " b " }, { 'x', "x$" }, { 'y', "$y" },
        { 0, NULL },
    };
    struct figfont *f = build_font(1, FULL_FONT, glyphs);

    expect("OP-48: full puts each glyph beside the one before, blank "
           "columns and all", f, SMUSH_DEFAULT, "ab", " a  b \n");
    expect("OP-48: full keeps hardblanks apart", f, SMUSH_DEFAULT, "xy",
           "x$$y\n");
    expect("OP-48: an empty string draws an empty figure of the font's "
           "height", f, SMUSH_DEFAULT, "", "\n");
    figfont_free(f);
}

static void test_kern(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a  \naa " }, { 'b', "  b\n bb" },
        { 'h', "h$ \nh$ " }, { 'i', " i\n i" },
        { 0, NULL },
    };
    struct figfont *f = build_font(2, KERN_FONT, glyphs);

    expect("OP-48: kern moves a glyph in until a row's visible "
           "sub-characters touch", f, SMUSH_DEFAULT, "ab",
           "a  b\naabb\n");
    expect("OP-48: kern treats a hardblank as visible, so it keeps glyphs "
           "apart", f, SMUSH_DEFAULT, "hi", "h$i\nh$i\n");
    figfont_free(f);
}

static void test_smush_mode(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "ax\nay" }, { 'b', "xb\nyb" }, { 'c', "xc\nzc" },
        { 0, NULL },
    };
    /* Smushing by default, by rule 1. */
    struct figfont *f = build_font(2, "1 0 0 129", glyphs);

    expect("OP-48: smush moves a glyph one column further when the "
           "sub-characters that touch merge", f, SMUSH_DEFAULT, "ab",
           "axb\nayb\n");
    expect("OP-48: smush only kerns when a row that touches cannot merge",
           f, SMUSH_DEFAULT, "ac", "axxc\nayzc\n");
    figfont_free(f);
}

/* --- The six rules and universal smushing -------------------------------- */

/*
 * Draws U+0100 "a" left and U+0101 right "b", both two columns wide, in a
 * font that smushes by rules (Full_Layout 128 + rules) in direction rtl,
 * and returns the middle of the figure: one character when left and right
 * merge, both when they only touch. In a right-to-left font the string is
 * U+0101 U+0100, so that U+0100 still ends up on the left.
 */
static char *middle(unsigned rules, int rtl, char left, char right)
{
    char layout[32];
    char rows[2][3];
    struct tglyph glyphs[3];
    struct figfont *f;
    char *got;
    size_t len;

    snprintf(layout, sizeof layout, "%u 0 %d %u", rules, rtl, 128 + rules);
    snprintf(rows[0], sizeof rows[0], "a%c", left);
    snprintf(rows[1], sizeof rows[1], "%cb", right);
    glyphs[0].code = 0x100;
    glyphs[0].rows = rows[0];
    glyphs[1].code = 0x101;
    glyphs[1].rows = rows[1];
    glyphs[2].code = 0;
    glyphs[2].rows = NULL;
    f = build_font(1, layout, glyphs);
    got = draw(f, SMUSH_DEFAULT, rtl ? "\xC4\x81\xC4\x80" : "\xC4\x80\xC4\x81");
    figfont_free(f);
    /* Drop "a" before and "b\n" after. */
    len = strlen(got);
    if (len >= 3 && got[0] == 'a' && strcmp(got + len - 2, "b\n") == 0) {
        memmove(got, got + 1, len - 3);
        got[len - 3] = '\0';
    }
    return got;
}

/* left and right with rules: what they give, "" ending the list. */
struct pair_case {
    char left;
    char right;
    const char *want; /* the merged character, or both when none */
};

/* Checks each case with rules, in direction rtl; one result for all. */
static void check_pairs(const char *name, unsigned rules, int rtl,
                        const struct pair_case *c)
{
    int ok = 1;

    for (; c->left != '\0'; c++) {
        char *got = middle(rules, rtl, c->left, c->right);

        if (strcmp(got, c->want) != 0) {
            if (ok) {
                unit_check(&u, 0, "%s", name);
            }
            ok = 0;
            unit_detail("'%c' and '%c': got \"%s\", want \"%s\"", c->left,
                        c->right, got, c->want);
        }
        free(got);
    }
    if (ok) {
        unit_check(&u, 1, "%s", name);
    }
}

static void test_rules(void)
{
    static const struct pair_case equal[] = {
        { '|', '|', "|" }, { 'x', 'x', "x" }, { '_', '_', "_" },
        { '$', '$', "$$" }, { 'x', 'y', "xy" },
        { 0, 0, NULL },
    };
    static const struct pair_case underscore[] = {
        { '_', '|', "|" }, { '_', '/', "/" }, { '_', '\\', "\\" },
        { '_', '[', "[" }, { '_', ']', "]" }, { '_', '{', "{" },
        { '_', '}', "}" }, { '_', '(', "(" }, { '_', ')', ")" },
        { '_', '<', "<" }, { '_', '>', ">" },
        { '|', '_', "|" }, { '/', '_', "/" }, { '\\', '_', "\\" },
        { '[', '_', "[" }, { ']', '_', "]" }, { '{', '_', "{" },
        { '}', '_', "}" }, { '(', '_', "(" }, { ')', '_', ")" },
        { '<', '_', "<" }, { '>', '_', ">" },
        { '_', '_', "__" }, { '_', 'x', "_x" }, { '-', '|', "-|" },
        { 0, 0, NULL },
    };
    static const struct pair_case hierarchy[] = {
        { '|', '/', "/" }, { '/', '|', "/" }, { '|', '\\', "\\" },
        { '\\', '[', "[" }, { ']', '/', "]" }, { '[', '{', "{" },
        { '}', ']', "}" }, { '{', '(', "(" }, { ')', '}', ")" },
        { '(', '<', "<" }, { '>', ')', ">" }, { '|', '>', ">" },
        { '<', '|', "<" },
        { '/', '\\', "/\\" }, { '[', ']', "[]" }, { '{', '}', "{}" },
        { '(', ')', "()" }, { '<', '>', "<>" }, { '|', '|', "||" },
        { '_', '|', "_|" },
        { 0, 0, NULL },
    };
    static const struct pair_case pairs[] = {
        { '[', ']', "|" }, { ']', '[', "|" }, { '{', '}', "|" },
        { '}', '{', "|" }, { '(', ')', "|" }, { ')', '(', "|" },
        { '[', ')', "[)" }, { '<', '>', "<>" }, { '/', '\\', "/\\" },
        { 0, 0, NULL },
    };
    static const struct pair_case big_x[] = {
        { '/', '\\', "|" }, { '\\', '/', "Y" }, { '>', '<', "X" },
        { '<', '>', "<>" }, { '/', '/', "//" }, { 'x', 'x', "xx" },
        { 0, 0, NULL },
    };
    static const struct pair_case hardblank[] = {
        { '$', '$', "$" }, { '$', 'x', "$x" }, { 'x', '$', "x$" },
        { 'x', 'x', "xx" },
        { 0, 0, NULL },
    };
    static const struct pair_case all[] = {
        { '$', '$', "$" }, { '|', '|', "|" }, { '_', '/', "/" },
        { '|', '(', "(" }, { '[', ']', "|" }, { '\\', '/', "Y" },
        { '$', 'x', "$x" }, { 'x', 'y', "xy" },
        { 0, 0, NULL },
    };
    static const struct pair_case universal[] = {
        { 'x', 'y', "y" }, { '|', '_', "_" }, { '$', 'y', "y" },
        { 'x', '$', "x" }, { '$', '$', "$" },
        { 0, 0, NULL },
    };

    check_pairs("OP-48: rule 1 merges two equal sub-characters, but not "
                "two hardblanks", SMUSH_RULE_EQUAL, 0, equal);
    check_pairs("OP-48: rule 2 lets an underscore give way to | / \\ [ ] "
                "{ } ( ) < >", SMUSH_RULE_UNDERSCORE, 0, underscore);
    check_pairs("OP-48: rule 3 keeps the later class of | /\\ [] {} () <>, "
                "and leaves one class alone", SMUSH_RULE_HIERARCHY, 0,
                hierarchy);
    check_pairs("OP-48: rule 4 turns opposite brackets, braces and "
                "parentheses into |", SMUSH_RULE_PAIR, 0, pairs);
    check_pairs("OP-48: rule 5 turns /\\ into |, \\/ into Y and >< into X, "
                "but not <>", SMUSH_RULE_BIG_X, 0, big_x);
    check_pairs("OP-48: rule 6 merges two hardblanks, and nothing else",
                SMUSH_RULE_HARDBLANK, 0, hardblank);
    check_pairs("OP-48: with several rules, each merges what it merges",
                63, 0, all);
    check_pairs("OP-48: a font with no rules smushes universally: the later "
                "glyph's sub-character wins over anything but a blank, and "
                "a visible one over a hardblank", 0, 0, universal);
}

static void test_rules_characters(void)
{
    /*
     * OP-113: FIGlet compares only the low byte of a wide sub-character
     * with the rules' ASCII characters, so it takes U+017C for | and U+015C
     * for \. marcii compares whole characters.
     */
    static const struct tglyph glyphs[] = {
        { 0x100, "a_" }, { 0x101, "\xC5\xBC" "b" }, { 0x102, "a\xC5\xBC" },
        { 0x103, "\xC5\x9C" "b" }, { 0x104, "/b" },
        { 0, NULL },
    };
    struct figfont *f = build_font(1, "15 0 0 143", glyphs);

    expect("OP-113: the rules apply to characters, not to the bytes they "
           "end in: U+017C is not |", f, SMUSH_DEFAULT,
           "\xC4\x80\xC4\x81", "a_\xC5\xBC" "b\n");
    expect("OP-48, OP-113: equal non-ASCII sub-characters merge by rule 1",
           f, SMUSH_DEFAULT, "\xC4\x82\xC4\x81", "a\xC5\xBC" "b\n");
    expect("OP-113: U+015C is not \\ for rule 3", f, SMUSH_DEFAULT,
           "\xC4\x82\xC4\x83", "a\xC5\xBC\xC5\x9C" "b\n");
    figfont_free(f);
}

/* --- FIGlet's details ---------------------------------------------------- */

static void test_narrow(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "ax" }, { 'n', "x" }, { 'b', "xb" },
        { 0, NULL },
    };
    struct figfont *f = build_font(1, "1 0 0 129", glyphs);

    expect("OP-48: as in FIGlet, a glyph one column wide never smushes, "
           "only kerns", f, SMUSH_DEFAULT, "an", "axx\n");
    expect("OP-48: as in FIGlet, nothing smushes into a glyph one column "
           "wide", f, SMUSH_DEFAULT, "nb", "xxb\n");
    expect("OP-48: two wide glyphs on each side of a narrow one only kern "
           "with it", f, SMUSH_DEFAULT, "anb", "axxxb\n");
    figfont_free(f);
}

static void test_edge(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "  a\n b " }, { 's', "   \n   " }, { 'x', "x\nx" },
        { 'h', " $\n x" },
        { 0, NULL },
    };
    struct figfont *f = build_font(2, KERN_FONT, glyphs);

    expect("OP-48: as in FIGlet, kern pushes the first glyph against the "
           "figure's edge, dropping the blank columns that start all its "
           "rows", f, SMUSH_DEFAULT, "a", " a\nb \n");
    expect("OP-48: smush also pushes the first glyph against the edge", f,
           SMUSH_SMUSH, "a", " a\nb \n");
    expect("OP-48: full keeps the first glyph's blank columns", f,
           SMUSH_FULL, "a", "  a\n b \n");
    expect("OP-48: a hardblank is not blank, so it stops the first glyph at "
           "the edge", f, SMUSH_DEFAULT, "h", "$\nx\n");
    expect("OP-48: under kern a glyph that is blank throughout takes no "
           "room", f, SMUSH_DEFAULT, "xsx", "xx\nxx\n");
    expect("OP-48: under full a blank glyph keeps its width", f, SMUSH_FULL,
           "xsx", "x   x\nx   x\n");
    expect("OP-48: a blank glyph at the start takes no room under kern", f,
           SMUSH_DEFAULT, "sx", "x\nx\n");
    figfont_free(f);
}

static void test_reach(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a\na" }, { 'q', "'\n " }, { 'b', "  \nbb" },
        { 0, NULL },
    };
    struct figfont *f = build_font(2, KERN_FONT, glyphs);

    expect("OP-48: a glyph moves past a partly blank glyph and touches the "
           "one before it", f, SMUSH_DEFAULT, "aqb", "a' \nabb\n");
    figfont_free(f);
}

/* --- Default layouts and overrides --------------------------------------- */

static void test_default_layout(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a|" }, { 'b', "|b" }, { 'c', "c$" }, { 'd', "$d" },
        { 0, NULL },
    };
    static const struct {
        const char *layout;
        const char *name;
        const char *ab;
        const char *cd;
    } cases[] = {
        { "-1 0 0 0", "OP-48: default: a font with Full_Layout 0 draws full "
          "width", "a||b\n", "c$$d\n" },
        { "0 0 0 64", "OP-48: default: Full_Layout 64 kerns", "a||b\n",
          "c$$d\n" },
        { "1 0 0 129", "OP-48: default: Full_Layout 128 smushes, by the "
          "rules in its low six bits", "a|b\n", "c$$d\n" },
        { "1 0 0 193", "OP-48: default: 128 wins over 64", "a|b\n",
          "c$$d\n" },
        { "0 0 0 128", "OP-48: default: Full_Layout 128 without rules "
          "smushes universally", "a|b\n", "c$d\n" },
        { "33 0 0 161", "OP-48: default: Full_Layout's rule 6 merges two "
          "hardblanks", "a|b\n", "c$d\n" },
        { "-1 0", "OP-48: default: a font without Full_Layout and with "
          "Old_Layout -1 draws full width", "a||b\n", "c$$d\n" },
        { "0 0", "OP-48: default: Old_Layout 0 kerns", "a||b\n",
          "c$$d\n" },
        { "1 0 0", "OP-48: default: a positive Old_Layout smushes by the "
          "rules it adds up, with or without Print_Direction", "a|b\n",
          "c$$d\n" },
        { "33 0", "OP-112: as in FIGlet, Old_Layout's rule 6 (32) is "
          "ignored: two hardblanks do not merge", "a|b\n", "c$$d\n" },
        { "32 0", "OP-112: Old_Layout 32 alone smushes with no rules left, "
          "universally", "a|b\n", "c$d\n" },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        struct figfont *f = build_font(1, cases[i].layout, glyphs);
        char *ab = draw(f, SMUSH_DEFAULT, "ab");
        char *cd = draw(f, SMUSH_DEFAULT, "cd");

        if (!unit_check(&u, strcmp(ab, cases[i].ab) == 0
                                && strcmp(cd, cases[i].cd) == 0,
                        "%s", cases[i].name)) {
            unit_detail_string("ab  ", ab);
            unit_detail_string("want", cases[i].ab);
            unit_detail_string("cd  ", cd);
            unit_detail_string("want", cases[i].cd);
        }
        free(ab);
        free(cd);
        figfont_free(f);
    }
}

static void test_overrides(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a| " }, { 'b', " |b" }, { 'x', "xy" }, { 'z', "zw" },
        { 0, NULL },
    };
    struct figfont *smushing = build_font(1, "1 0 0 129", glyphs);
    struct figfont *kerning = build_font(1, "0 0 0 65", glyphs);
    struct figfont *plain = build_font(1, KERN_FONT, glyphs);
    struct figfont *full = build_font(1, FULL_FONT, glyphs);
    struct smush_mode m;

    expect("OP-04: full overrides a font that smushes", smushing,
           SMUSH_FULL, "ab", "a|  |b\n");
    expect("OP-04: kern overrides a font that smushes, and ignores its "
           "rules", smushing, SMUSH_KERN, "ab", "a||b\n");
    expect("OP-04: kern overrides a font that draws full width", full,
           SMUSH_KERN, "ab", "a||b\n");
    expect("OP-48: smush uses the font's rules even when its own layout "
           "is kern", kerning, SMUSH_SMUSH, "ab", "a|b\n");
    expect("OP-48: ...and draws by its own layout without an override",
           kerning, SMUSH_DEFAULT, "ab", "a||b\n");
    expect("OP-48: smush on a font without rules smushes universally",
           plain, SMUSH_SMUSH, "xz", "xzw\n");
    expect("OP-48: smush on a full-width font without rules smushes "
           "universally", full, SMUSH_SMUSH, "xz", "xzw\n");

    m = smush_mode(smushing, SMUSH_DEFAULT);
    unit_check(&u, m.layout == SMUSH_SMUSH && m.rules == 1
                       && !m.right_to_left,
               "OP-48: smush_mode gives the font's own layout and rules "
               "for default");
    m = smush_mode(kerning, SMUSH_FULL);
    unit_check(&u, m.layout == SMUSH_FULL && m.rules == 1,
               "OP-04: smush_mode gives the override, and still the font's "
               "rules");
    figfont_free(smushing);
    figfont_free(kerning);
    figfont_free(plain);
    figfont_free(full);
}

/* --- Right to left (OP-110) ---------------------------------------------- */

static void test_right_to_left(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a  \naa " }, { 'b', "  b\n bb" }, { 's', "s \ns " },
        { 0, NULL },
    };
    static const struct tglyph dots[] = {
        { 'a', "a." }, { 'b', ".b" },
        { 0, NULL },
    };
    static const struct pair_case big_x[] = {
        { '/', '\\', "|" }, { '\\', '/', "Y" }, { '>', '<', "X" },
        { '<', '>', "<>" },
        { 0, 0, NULL },
    };
    static const struct pair_case universal[] = {
        { 'x', 'y', "x" }, { '$', 'y', "y" }, { 'x', '$', "x" },
        { 0, 0, NULL },
    };
    struct figfont *full = build_font(2, "-1 0 1 0", glyphs);
    struct figfont *kern = build_font(2, "0 0 1 64", glyphs);
    struct figfont *rule1 = build_font(1, "1 0 1 129", dots);
    struct smush_mode m;
    char ba[301];
    char want[452];
    int i;

    m = smush_mode(kern, SMUSH_DEFAULT);
    unit_check(&u, m.right_to_left,
               "OP-110: a font with Print_Direction 1 is right to left");
    expect("OP-110: a right-to-left font draws its string from right to "
           "left", full, SMUSH_DEFAULT, "ba", "a    b\naa  bb\n");
    expect("OP-110: right to left, kern moves each new glyph in from the "
           "left until it touches", kern, SMUSH_DEFAULT, "ba",
           "a  b\naabb\n");
    expect("OP-110: right to left, kern pushes the first glyph against the "
           "right edge, dropping the blank columns that end all its rows",
           kern, SMUSH_DEFAULT, "s", "s\ns\n");
    expect("OP-110: right to left, full keeps them", full, SMUSH_DEFAULT,
           "s", "s \ns \n");
    /* "baba...", drawn right to left: "a." and ".b" smush into "a.b". */
    for (i = 0; i < 150; i++) {
        memcpy(ba + 2 * i, "ba", 2);
        memcpy(want + 3 * i, "a.b", 3);
    }
    ba[300] = '\0';
    memcpy(want + 450, "\n", 2);
    expect("OP-110: right to left, a string of 300 glyphs grows to the "
           "left", rule1, SMUSH_DEFAULT, ba, want);
    check_pairs("OP-110: right to left, rule 5 still reads the pair from "
                "left to right", SMUSH_RULE_BIG_X, 1, big_x);
    check_pairs("OP-110: right to left, universal smushing keeps the later "
                "glyph's sub-character, the left one", 0, 1, universal);
    figfont_free(full);
    figfont_free(kern);
    figfont_free(rule1);
}

/* --- Ragged glyphs (OP-111) ---------------------------------------------- */

static void test_ragged(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a\naaa" }, { 'b', "b\nb" }, { 'c', "cc\n" },
        { 'd', "d\n " },
        { 0, NULL },
    };
    struct figfont *f = build_font(2, FULL_FONT, glyphs);
    struct figfont *k = build_font(2, KERN_FONT, glyphs);
    const struct figfont_glyph *g = figfont_glyph(f, 'a');

    unit_check_long(&u, (long)smush_glyph_width(f, g), 3,
                    "OP-111: a glyph is as wide as its widest row");
    expect("OP-111: a row shorter than its glyph is blank to its right",
           f, SMUSH_DEFAULT, "ab", "a  b\naaab\n");
    expect("OP-111: ...also when the shorter row is empty", f,
           SMUSH_DEFAULT, "cb", "ccb\n  b\n");
    expect("OP-111: kern moves the next glyph over the blank part of a "
           "short row", k, SMUSH_DEFAULT, "ad", "a d\naaa\n");
    figfont_free(f);
    figfont_free(k);
}

/* --- Strings ------------------------------------------------------------- */

static void test_strings(void)
{
    static const struct tglyph glyphs[] = {
        { 'a', "a." }, { 'b', ".b" },
        { 0, NULL },
    };
    struct figfont *f = build_font(1, "1 0 0 129", glyphs);
    struct smush_figure fig;
    struct arena a;
    uint32_t chars[300];
    size_t i;
    size_t k;
    int ok;

    expect("OP-03: drawing stops at the first character the font lacks, "
           "for the caller to fall back", f, SMUSH_DEFAULT,
           "ab\xC4\x80" "ab", "stopped at 2");

    /* A string far wider than a new figure's room. */
    for (i = 0; i < 300; i++) {
        chars[i] = i % 2 == 0 ? 'a' : 'b';
    }
    arena_init(&a);
    smush_begin(&fig, f, SMUSH_DEFAULT, &a);
    ok = smush_add_chars(&fig, chars, 300) == 300 && fig.width == 450;
    for (k = 0; ok && k < fig.width; k++) {
        ok = smush_row(&fig, 0)[k] == (k % 3 == 0 ? 'a'
                                       : k % 3 == 1 ? '.' : 'b');
    }
    unit_check(&u, ok, "OP-48: a string of 300 glyphs draws in full: "
               "\"a.b\" 150 times");
    arena_free(&a);
    figfont_free(f);
}

static void test_standard(void)
{
    /* figlet "Hello, World!": the Standard font smushes by rules 1 to 4. */
    static const char want[] =
        " _   _      _ _         __        __         _     _ _ \n"
        "| | | | ___| | | ___    \\ \\      / /__  _ __| | __| | |\n"
        "| |_| |/ _ \\ | |/ _ \\    \\ \\ /\\ / / _ \\| '__| |/ _` | |\n"
        "|  _  |  __/ | | (_) |    \\ V  V / (_) | |  | | (_| |_|\n"
        "|_| |_|\\___|_|_|\\___( )    \\_/\\_/ \\___/|_|  |_|\\__,_(_)\n"
        "                    |/                                 \n";
    struct figfont *f = figfont_standard();
    char *got = draw(f, SMUSH_DEFAULT, "Hello, World!");
    char *p;

    /* Hardblanks are drawn as spaces. */
    for (p = got; *p != '\0'; p++) {
        if (*p == '$') {
            *p = ' ';
        }
    }
    unit_check_string(&u, got, want, "OP-05: the built-in Standard font "
                      "draws \"Hello, World!\" as figlet does");
    free(got);
    figfont_free(f);
}

int main(void)
{
    utf8_init_locale();
    unit_begin(&u, "smush");
    test_full();
    test_kern();
    test_smush_mode();
    test_rules();
    test_rules_characters();
    test_narrow();
    test_edge();
    test_reach();
    test_default_layout();
    test_overrides();
    test_right_to_left();
    test_ragged();
    test_strings();
    test_standard();
    diag_finish();
    return unit_end(&u);
}
