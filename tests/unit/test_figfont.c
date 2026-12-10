/*
 * Unit tests for src/figfont.c: reading FIGfont (.flf) and TOIlet (.tlf)
 * files (SPEC.md § Fonts; OP-01, OP-05, OP-39), with the rules of OP-75
 * (malformed fonts), OP-76 (bytes outside UTF-8) and OP-77 (the
 * description). tests/figlet_fonts.sh checks the parser against figlet on
 * the fonts of the FIGlet 2.2.5 distribution.
 *
 * Each case reads a font in a child process, so it sees only its own
 * warnings (diag prints a warning once per run) and a crash fails only that
 * case. The child prints the font as text (show_font); the parent compares
 * that, and the whole of stderr, with what the case expects. Every case's
 * font file is named x.flf in warnings.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "diag.h"
#include "figfont.h"
#include "gen/standard_flf.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* --- Showing a font as text ---------------------------------------------- */

/* Printable ASCII as it is; anything else as <U+XXXX>. */
static void show_char(uint32_t c)
{
    if (c >= 0x20 && c < 0x7F) {
        putchar((int)c);
    } else {
        printf("<U+%04lX>", (unsigned long)c);
    }
}

/* "U+0041 [row][row]...", or "U+0041 none". */
static void show_glyph(const struct figfont *f, uint32_t code)
{
    const struct figfont_glyph *g = figfont_glyph(f, code);
    size_t i;
    int r;

    printf("U+%04lX", (unsigned long)code);
    if (g == NULL) {
        printf(" none\n");
        return;
    }
    putchar(' ');
    for (r = 0; r < f->height; r++) {
        putchar('[');
        for (i = 0; i < g->rows[r].len; i++) {
            show_char(g->rows[r].chars[i]);
        }
        putchar(']');
    }
    putchar('\n');
}

/*
 * The header's values, the description, then the glyphs for codes, a list
 * of hexadecimal codes; with codes NULL, every glyph when there are at most
 * 24.
 */
static void show_font(const struct figfont *f, const char *codes)
{
    size_t i;

    printf("%s hardblank U+%04lX height %d baseline %d max_length %d "
           "old_layout %d print_direction %d full_layout %d codetag_count %d "
           "codetags_read %zu glyphs %zu\n",
           f->format == FIGFONT_TLF ? "tlf" : "flf",
           (unsigned long)f->hardblank, f->height, f->baseline, f->max_length,
           f->old_layout, f->print_direction, f->full_layout,
           f->codetag_count, f->codetags_read, f->glyph_count);
    printf("description \"%s\"\n", f->description);
    if (codes != NULL) {
        const char *p = codes;

        while (*p != '\0') {
            char *end;
            unsigned long code = strtoul(p, &end, 16);

            if (end == p) {
                break;
            }
            show_glyph(f, (uint32_t)code);
            p = end;
        }
    } else if (f->glyph_count <= 24) {
        for (i = 0; i < f->glyph_count; i++) {
            show_glyph(f, f->glyphs[i].code);
        }
    }
}

/* --- Cases --------------------------------------------------------------- */

struct font_case {
    const char *text; /* the font file */
    size_t len;       /* its length; 0 means strlen(text) */
    const char *show; /* for show_font */
};

static int read_case(void *arg)
{
    const struct font_case *fc = arg;
    size_t len = fc->len != 0 ? fc->len : strlen(fc->text);
    struct figfont *f = figfont_parse(fc->text, len, "Test", "x.flf");

    if (f == NULL) {
        printf("refused\n");
    } else {
        show_font(f, fc->show);
    }
    figfont_free(f);
    fflush(stdout);
    return diag_finish();
}

/*
 * Reads text (len bytes, or all of it when len is 0) in a child, and checks
 * that it prints want (show_font's output, or "refused\n") and exactly the
 * warnings warn.
 */
static void expect_len(const char *name, const char *text, size_t len,
                       const char *show, const char *want, const char *warn)
{
    struct font_case fc;
    struct unit_child c;
    int ok;

    fc.text = text;
    fc.len = len;
    fc.show = show;
    unit_run(&c, read_case, &fc, 0);
    ok = c.status == 0 && strcmp(c.out, want) == 0
         && strcmp(c.err, warn) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d, want 0", c.status);
        unit_detail_string("got ", c.out);
        unit_detail_string("want", want);
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", warn);
    }
    unit_child_free(&c);
}

static void expect(const char *name, const char *text, const char *show,
                   const char *want, const char *warn)
{
    expect_len(name, text, 0, show, want, warn);
}

/* Expects the font to be refused with exactly the warning warn. */
static void expect_refused(const char *name, const char *text,
                           const char *warn)
{
    expect(name, text, NULL, "refused\n", warn);
}

/*
 * A font file: head, then the 102 required characters, each drawn as rows
 * "r@" (the last "r@@") of the given height, then tail. From malloc.
 */
static char *with_required(const char *head, int height, const char *tail)
{
    size_t len = strlen(head) + 102 * (size_t)height * 4 + strlen(tail) + 1;
    char *s = malloc(len);
    char *p;
    int i;
    int r;

    if (s == NULL) {
        perror("test_figfont: malloc");
        exit(2);
    }
    p = s + sprintf(s, "%s", head);
    for (i = 0; i < 102; i++) {
        for (r = 0; r < height; r++) {
            p += sprintf(p, r == height - 1 ? "r@@\n" : "r@\n");
        }
    }
    sprintf(p, "%s", tail);
    return s;
}

/* The line show_font prints first, for a height-1 font. */
#define FLF1(baseline, codetags, glyphs) \
    "flf hardblank U+0024 height 1 baseline " baseline " max_length 4 " \
    "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 " \
    "codetags_read " codetags " glyphs " glyphs "\n"

/* The same for a height-2 font. */
#define FLF2(baseline, codetags, glyphs) \
    "flf hardblank U+0024 height 2 baseline " baseline " max_length 4 " \
    "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 " \
    "codetags_read " codetags " glyphs " glyphs "\n"

#define NO_DESCRIPTION "description \"\"\n"

/* "marcii: warning: font file 'x.flf' is not usable: <text>\n" */
#define NOT_USABLE(text) \
    "marcii: warning: font file 'x.flf' is not usable: " text "\n"

/* "marcii: warning: font file 'x.flf', line <n>: <text>\n" */
#define AT_LINE(n, text) \
    "marcii: warning: font file 'x.flf', line " n ": " text "\n"

static void test_header(void)
{
    expect("the header's five required values; the three optional ones are "
           "absent",
           "flf2a$ 1 1 4 0 1\nTest\n$@\n!@\n", NULL,
           FLF1("1", "0", "2")
           "description \"Test\"\n"
           "U+0020 [$]\n"
           "U+0021 [!]\n",
           "");
    expect("the header's eight values, and words after them, which are "
           "ignored as in FIGlet",
           "flf2a$ 2 1 8 15 0 1 24463 0 more words\n$@\n$@@\n", NULL,
           "flf hardblank U+0024 height 2 baseline 1 max_length 8 "
           "old_layout 15 print_direction 1 full_layout 24463 "
           "codetag_count 0 codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [$][$]\n",
           "");
    expect("Print_Direction without Full_Layout",
           "flf2a$ 1 1 4 -1 0 1\n$@\n", NULL,
           "flf hardblank U+0024 height 1 baseline 1 max_length 4 "
           "old_layout -1 print_direction 1 full_layout -1 "
           "codetag_count -1 codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [$]\n",
           "");
    expect("OP-01: the signature tlf2a is a TOIlet font",
           "tlf2a$ 1 1 4 0 0\n$@\n", NULL,
           "tlf hardblank U+0024 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [$]\n",
           "");
    expect("the letter after flf2 is ignored, as in FIGlet",
           "flf2b# 1 1 4 0 0\n#@\n", NULL,
           "flf hardblank U+0023 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [#]\n",
           "");
    expect("a DEL hardblank, as in bubble.flf, digital.flf and term.flf",
           "flf2a\177 1 1 4 0 0\n\177@\n", NULL,
           "flf hardblank U+007F height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [<U+007F>]\n",
           "");
    expect("the first number may follow the hardblank directly, as in "
           "FIGlet",
           "flf2a$1 1 4 0 0\n$@\n", NULL,
           FLF1("1", "0", "1") NO_DESCRIPTION "U+0020 [$]\n", "");
    expect("OP-76: a hardblank in UTF-8 is one character",
           "tlf2a\302\240 1 1 4 0 0\n\302\240@\n", NULL,
           "tlf hardblank U+00A0 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [<U+00A0>]\n",
           "");
    expect("OP-76: a hardblank byte outside UTF-8 is its Latin-1 character",
           "flf2a\244 1 1 4 0 0\n\244@\n", NULL,
           "flf hardblank U+00A4 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           NO_DESCRIPTION
           "U+0020 [<U+00A4>]\n",
           "");
}

static void test_header_refused(void)
{
    const char *sig = NOT_USABLE("it does not start with flf2a or tlf2a, so "
                                 "it is not a FIGfont or TOIlet font");

    expect_refused("OP-75: an empty file is refused", "", sig);
    expect_refused("OP-75: a file without flf2a or tlf2a is refused",
                   "flf3a$ 1 1 4 0 0\n$@\n", sig);
    expect_refused("OP-75: a byte-order mark before flf2a is refused, as in "
                   "FIGlet",
                   "\357\273\277flf2a$ 1 1 4 0 0\n$@\n", sig);
    expect_refused("OP-01: a zipped font is refused",
                   "PK\003\004\024\000\000\000\010\000", NOT_USABLE(
                   "it is zipped, and marcii does not read zipped fonts"));
    expect_refused("OP-75: a header without a hardblank is refused",
                   "flf2a\n$@\n", NOT_USABLE("its header has no hardblank"));
    expect_refused("OP-75: a header of only flf2 is refused",
                   "flf2", NOT_USABLE("its header has no hardblank"));
    expect_refused("OP-75: a header without Height is refused",
                   "flf2a$\n$@\n", NOT_USABLE("its header has no Height"));
    expect_refused("OP-75: a header without Baseline is refused",
                   "flf2a$ 1 x 4 0 0\n$@\n",
                   NOT_USABLE("its header has no Baseline"));
    expect_refused("OP-75: a header without Comment_Lines is refused",
                   "flf2a$ 1 1 4 0\n$@\n",
                   NOT_USABLE("its header has no Comment_Lines"));
    expect_refused("OP-75: Height 0 is refused",
                   "flf2a$ 0 1 4 0 0\n$@\n",
                   NOT_USABLE("its header gives Height 0, but it must be 1 "
                              "or more"));
    expect_refused("OP-75: Old_Layout 64 is refused",
                   "flf2a$ 1 1 4 64 0\n$@\n",
                   NOT_USABLE("its header gives Old_Layout 64, but it must "
                              "be from -1 to 63"));
    expect_refused("OP-75: Old_Layout -2 is refused",
                   "flf2a$ 1 1 4 -2 0\n$@\n",
                   NOT_USABLE("its header gives Old_Layout -2, but it must "
                              "be from -1 to 63"));
    expect_refused("OP-75: a number too big for an int is refused where the "
                   "range is limited",
                   "flf2a$ 1 1 4 99999999999 0\n$@\n",
                   NOT_USABLE("its header gives Old_Layout 2147483647, but "
                              "it must be from -1 to 63"));
    expect_refused("OP-75: Comment_Lines -1 is refused",
                   "flf2a$ 1 1 4 0 -1\n$@\n",
                   NOT_USABLE("its header gives Comment_Lines -1, but it "
                              "must be 0 or more"));
    expect_refused("OP-75: Print_Direction 2 is refused",
                   "flf2a$ 1 1 4 0 0 2\n$@\n",
                   NOT_USABLE("its header gives Print_Direction 2, but it "
                              "must be from 0 to 1"));
    expect_refused("OP-75: Full_Layout 32768 is refused",
                   "flf2a$ 1 1 4 0 0 0 32768\n$@\n",
                   NOT_USABLE("its header gives Full_Layout 32768, but it "
                              "must be from 0 to 32767"));
    expect_refused("OP-75: Full_Layout -1 is refused",
                   "flf2a$ 1 1 4 0 0 0 -1\n$@\n",
                   NOT_USABLE("its header gives Full_Layout -1, but it must "
                              "be from 0 to 32767"));
    expect_refused("OP-75: a file that ends inside its comments is refused",
                   "flf2a$ 1 1 4 0 3\none\ntwo\n",
                   NOT_USABLE("it ends inside its comments, which its "
                              "header says take 3 lines"));
    expect_refused("OP-75: a file with no complete character is refused",
                   "flf2a$ 2 1 4 0 1\nTest\n$@\n",
                   NOT_USABLE("it ends before its first character is "
                              "complete"));
    expect_refused("OP-75: a file with nothing after its header is refused",
                   "flf2a$ 1 1 4 0 0\n",
                   NOT_USABLE("it ends before its first character is "
                              "complete"));
    expect_refused("OP-75: a Height beyond the file's length is refused",
                   "flf2a$ 99999999999 1 4 0 0\n$@\n",
                   NOT_USABLE("it ends before its first character is "
                              "complete"));
}

static void test_baseline(void)
{
    expect("OP-75: Baseline 0 is moved to 1, with a warning",
           "flf2a$ 2 0 4 0 0\n$@\n$@@\n", NULL,
           FLF2("1", "0", "1") NO_DESCRIPTION "U+0020 [$][$]\n",
           AT_LINE("1", "Baseline 0 is outside 1 to 2; using 1"));
    expect("OP-75: Baseline above Height is moved to Height, with a "
           "warning",
           "flf2a$ 2 3 4 0 0\n$@\n$@@\n", NULL,
           FLF2("2", "0", "1") NO_DESCRIPTION "U+0020 [$][$]\n",
           AT_LINE("1", "Baseline 3 is outside 1 to 2; using 2"));
}

static void test_rows(void)
{
    expect("rows lose trailing whitespace, then the run of endmarks at "
           "their end, as in FIGlet",
           "flf2a$ 1 1 8 0 0\n"
           " _ @\n"      /* one endmark */
           "x@@\n"       /* two */
           "x@  \t\r\n"  /* whitespace after the endmark */
           "ab#\n"       /* any character can be the endmark */
           "a@@@\n"      /* a run of any length goes */
           "@@\n"        /* only endmarks: an empty row */
           "   \n"       /* only whitespace: an empty row */
           "abc\n"       /* no endmark: the last character is taken as one */
           "$$@\n"       /* hardblanks stay */
           "a@b@\n"      /* an endmark inside the row stays */
           "ab bb\n",    /* the run before the whitespace goes */
           NULL,
           "flf hardblank U+0024 height 1 baseline 1 max_length 8 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 11\n"
           NO_DESCRIPTION
           "U+0020 [ _ ]\n"
           "U+0021 [x]\n"
           "U+0022 [x]\n"
           "U+0023 [ab]\n"
           "U+0024 [a]\n"
           "U+0025 []\n"
           "U+0026 []\n"
           "U+0027 [ab]\n"
           "U+0028 [$$]\n"
           "U+0029 [a@b]\n"
           "U+002A [ab ]\n",
           "");
    expect("the rows of one glyph may differ in width, as in FIGlet",
           "flf2a$ 2 1 4 0 0\nab@\nabcd@@\n", NULL,
           FLF2("1", "0", "1") NO_DESCRIPTION "U+0020 [ab][abcd]\n", "");
    expect("lines may end in LF, CR LF or CR",
           "flf2a$ 2 1 4 0 1\r\nTest\r_@\n_@@\r\n!@\r.@@\n", NULL,
           FLF2("1", "0", "2")
           "description \"Test\"\n"
           "U+0020 [_][_]\n"
           "U+0021 [!][.]\n",
           "");
    expect("a last line without a line end is read (FIGlet empties it)",
           "flf2a$ 1 1 4 0 0\n$@\n!@", NULL,
           FLF1("1", "0", "2") NO_DESCRIPTION
           "U+0020 [$]\n"
           "U+0021 [!]\n",
           "");
}

static void test_encoding(void)
{
    expect("OP-76: rows are read as UTF-8; a byte outside UTF-8 is its "
           "Latin-1 character",
           "flf2a$ 1 1 4 0 0\n"
           "\304@\n"                 /* Latin-1 Ä */
           "\342\226\210@\n"         /* U+2588 in UTF-8 */
           "\360\237\230\200@\n"     /* U+1F600 */
           "\342\202@\n"             /* a sequence cut short: two bytes */
           "\300\257@\n"             /* an overlong form */
           "\200@\n"                 /* a stray continuation byte */
           "\355\240\200@\n"         /* a surrogate */
           "x\342\226\210\342\226\210\n", /* an endmark in UTF-8 */
           NULL,
           FLF1("1", "0", "8") NO_DESCRIPTION
           "U+0020 [<U+00C4>]\n"
           "U+0021 [<U+2588>]\n"
           "U+0022 [<U+1F600>]\n"
           "U+0023 [<U+00E2><U+0082>]\n"
           "U+0024 [<U+00C0><U+00AF>]\n"
           "U+0025 [<U+0080>]\n"
           "U+0026 [<U+00ED><U+00A0><U+0080>]\n"
           "U+0027 [x]\n",
           "");
}

static void test_early_end(void)
{
    char head[64];
    char *text;
    char *p;
    int c;

    /* 95 characters: the ASCII ones, without the Deutsch ones. */
    text = malloc(32 + 95 * 3 + 1);
    if (text == NULL) {
        perror("test_figfont: malloc");
        exit(2);
    }
    snprintf(head, sizeof head, "flf2a$ 1 1 4 0 0\n");
    p = text + sprintf(text, "%s", head);
    for (c = 32; c <= 126; c++) {
        p += sprintf(p, "%c%c\n", c == '@' ? 'a' : c, '@');
    }
    expect("OP-75: a font may end after any character, so fonts without "
           "the Deutsch characters load, silently",
           text, "41 C4 DF",
           FLF1("1", "0", "95") NO_DESCRIPTION
           "U+0041 [A]\n"
           "U+00C4 none\n"
           "U+00DF none\n",
           "");
    free(text);

    text = with_required("flf2a$ 1 1 4 0 0\n", 1, "");
    expect("all 102 required characters, in their order",
           text, "20 7E C4 D6 DC E4 F6 FC DF",
           FLF1("1", "0", "102") NO_DESCRIPTION
           "U+0020 [r]\n"
           "U+007E [r]\n"
           "U+00C4 [r]\n"
           "U+00D6 [r]\n"
           "U+00DC [r]\n"
           "U+00E4 [r]\n"
           "U+00F6 [r]\n"
           "U+00FC [r]\n"
           "U+00DF [r]\n",
           "");
    free(text);

    expect("OP-75: blank lines at the end are empty rows, as in FIGlet, "
           "and the rest is ignored silently",
           "flf2a$ 2 1 4 0 0\n$@\n$@@\n!@\n.@@\n\n \n\t\n", NULL,
           FLF2("1", "0", "3") NO_DESCRIPTION
           "U+0020 [$][$]\n"
           "U+0021 [!][.]\n"
           "U+0022 [][]\n",
           "");
    expect("OP-75: a file that ends inside a required character warns and "
           "leaves it out",
           "flf2a$ 2 1 4 0 0\n$@\n$@@\n!@\n", NULL,
           FLF2("1", "0", "1") NO_DESCRIPTION "U+0020 [$][$]\n",
           AT_LINE("4", "the file ends inside a character, which is left "
                   "out"));
}

static void test_code_tags(void)
{
    char *text;

    text = with_required("flf2a$ 1 1 4 0 0\n", 1,
                         "161  INVERTED EXCLAMATION MARK\n!@\n"
                         "0xA2  CENT SIGN\nc@\n"
                         "0XA3\nL@\n"
                         "0244  (octal for 164)\no@\n"
                         "  +165\nY@\n"
                         "-2  a negative code\nn@\n"
                         "-1\nm@\n"
                         "0x110000\nb@\n"
                         "0xD800  a surrogate\ns@\n"
                         "99999999999999999999\nh@\n"
                         "0  the missing character\n?@\n"
                         "65  A again\na@\n"
                         "161\ni@\n");
    expect("code tags: decimal, hexadecimal and octal, with a sign and a "
           "comment, as FIGlet reads them; OP-75: unusable codes are "
           "dropped; the last of a code wins",
           text, "41 A1 A2 A3 A4 A5 0 D800",
           FLF1("1", "13", "108") NO_DESCRIPTION
           "U+0041 [a]\n"
           "U+00A1 [i]\n"
           "U+00A2 [c]\n"
           "U+00A3 [L]\n"
           "U+00A4 [o]\n"
           "U+00A5 [Y]\n"
           "U+0000 [?]\n"
           "U+D800 none\n",
           "");
    free(text);

    text = with_required("flf2a$ 1 1 4 0 0 0 64 2\n", 1,
                         "161\n!@\n\n   \n\t\n162\nc@\n\n\n");
    expect("OP-75: blank lines between code-tagged characters are skipped, "
           "as TOIlet does",
           text, "A1 A2",
           "flf hardblank U+0024 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout 64 codetag_count 2 "
           "codetags_read 2 glyphs 104\n"
           NO_DESCRIPTION
           "U+00A1 [!]\n"
           "U+00A2 [c]\n",
           "");
    free(text);

    text = with_required("flf2a$ 1 1 4 0 0 0 64 5\n", 1,
                         "161\n!@\n");
    expect("OP-75: a wrong Codetag_Count is ignored, as in FIGlet",
           text, "A1",
           "flf hardblank U+0024 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout 64 codetag_count 5 "
           "codetags_read 1 glyphs 103\n"
           NO_DESCRIPTION
           "U+00A1 [!]\n",
           "");
    free(text);

    /* The header is line 1, the required characters lines 2 to 103. */
    text = with_required("flf2a$ 1 1 4 0 0\n", 1,
                         "161\n!@\nnot a code tag\n162\nc@\n");
    expect("OP-75: a line that is not a code tag ends the font, with a "
           "warning, as FIGlet stops reading there",
           text, "A1 A2",
           FLF1("1", "1", "103") NO_DESCRIPTION
           "U+00A1 [!]\n"
           "U+00A2 none\n",
           AT_LINE("106", "this line is not a code tag, so it and the rest "
                   "of the file are ignored"));
    free(text);

    /* Height 2: the required characters take lines 2 to 205. */
    text = with_required("flf2a$ 2 1 4 0 0\n", 2, "161\n!@\n");
    expect("OP-75: a file that ends inside a code-tagged character warns "
           "and leaves it out",
           text, "A1",
           FLF2("1", "0", "102") NO_DESCRIPTION "U+00A1 none\n",
           AT_LINE("206", "the file ends inside a character, which is left "
                   "out"));
    free(text);
}

static void test_description(void)
{
    /* The first comment line is cut at its NUL to "== ", which has no
     * letter; the second to "ab ". */
    static const char with_nul[] =
        "flf2a$ 1 1 4 0 2\n== \0ab\nab \0cd\n$@\n";

    expect("OP-39, OP-77: the description is the first comment line, "
           "without the whitespace around it",
           "flf2a$ 1 1 4 0 2\r\n  Test font \t\r\nsecond line\r\n$@\r\n",
           NULL,
           FLF1("1", "0", "1")
           "description \"Test font\"\n"
           "U+0020 [$]\n",
           "");
    expect("OP-39: with no comment lines, the description is empty",
           "flf2a$ 1 1 4 0 0\n$@\n", NULL,
           FLF1("1", "0", "1") NO_DESCRIPTION "U+0020 [$]\n", "");
    expect("OP-77: blank comment lines are passed over",
           "flf2a$ 1 1 4 0 3\n\n \t\n  Test font\n$@\n", NULL,
           FLF1("1", "0", "1")
           "description \"Test font\"\n"
           "U+0020 [$]\n",
           "");
    expect("OP-77: comment lines of decoration, such as the row of = that "
           "starts TOIlet's fonts, are passed over",
           "tlf2a$ 1 1 4 0 4\n=====\n- - -\n  This is future.tlf\nmore\n"
           "$@\n", NULL,
           "tlf hardblank U+0024 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           "description \"This is future.tlf\"\n"
           "U+0020 [$]\n",
           "");
    expect("OP-77: a digit is enough",
           "flf2a$ 1 1 4 0 2\n-- * --\n 2006/10/01 --\n$@\n", NULL,
           FLF1("1", "0", "1")
           "description \"2006/10/01 --\"\n"
           "U+0020 [$]\n",
           "");
    expect("OP-77: a letter outside ASCII counts, and a symbol outside "
           "ASCII does not",
           "tlf2a$ 1 1 4 0 2\n"
           "\342\225\220\342\225\220\342\225\220\n"   /* three U+2550 */
           "~ \316\273 ~\n"                           /* ~ U+03BB ~ */
           "$@\n", NULL,
           "tlf hardblank U+0024 height 1 baseline 1 max_length 4 "
           "old_layout 0 print_direction 0 full_layout -1 codetag_count -1 "
           "codetags_read 0 glyphs 1\n"
           "description \"~ \316\273 ~\"\n"
           "U+0020 [$]\n",
           "");
    expect("OP-77: with no comment line that has a letter or digit, the "
           "description is empty",
           "flf2a$ 1 1 4 0 2\n=====\n_ _ _\n$@\n", NULL,
           FLF1("1", "0", "1") NO_DESCRIPTION "U+0020 [$]\n", "");
    expect("OP-76: the description is UTF-8, with Latin-1 bytes converted",
           "flf2a$ 1 1 4 0 1\nCaf\351 \342\200\234Bold\342\200\235\n$@\n",
           NULL,
           FLF1("1", "0", "1")
           "description \"Caf\303\251 \342\200\234Bold\342\200\235\"\n"
           "U+0020 [$]\n",
           "");
    expect_len("a comment line stops at a NUL character, so a letter after "
               "it does not count, and the description loses the "
               "whitespace before it",
               with_nul, sizeof with_nul - 1, NULL,
               FLF1("1", "0", "1")
               "description \"ab\"\n"
               "U+0020 [$]\n",
               "");
}

/* --- The built-in Standard font (OP-05) ---------------------------------- */

static int show_standard(void *arg)
{
    struct figfont *f = figfont_standard();

    (void)arg;
    printf("name %s\n", f->name);
    show_font(f, "41 A1 100 C4 4E00");
    figfont_free(f);
    fflush(stdout);
    return diag_finish();
}

static void test_standard(void)
{
    struct unit_child c;
    const char *want =
        "name Standard\n"
        "flf hardblank U+0024 height 6 baseline 5 max_length 16 "
        "old_layout 15 print_direction 0 full_layout 24463 "
        "codetag_count 229 codetags_read 229 glyphs 324\n"
        "description \"Standard by Glenn Chappell & Ian Chai 3/93 -- based "
        "on Frank's .sig\"\n"
        "U+0041 [     _    ][    / \\   ][   / _ \\  ][  / ___ \\ ]"
        "[ /_/   \\_\\][          ]\n"
        "U+00A1 [  _ ][ (_)][ | |][ | |][ |_|][    ]\n"
        "U+0100 [   ____ ][  /___/ ][   /_\\  ][  / _ \\ ][ /_/ \\_\\]"
        "[        ]\n"
        "U+00C4 [  _   _ ][ (_)_(_)][   /_\\  ][  / _ \\ ][ /_/ \\_\\]"
        "[        ]\n"
        "U+4E00 none\n";
    int ok;

    unit_run(&c, show_standard, NULL, 0);
    ok = c.status == 0 && strcmp(c.out, want) == 0 && c.err[0] == '\0';
    if (!unit_check(&u, ok, "OP-05: the built-in Standard font loads with "
                    "no warning, and reads as FIGlet reads it")) {
        unit_detail("exit status %d, want 0", c.status);
        unit_detail_string("got ", c.out);
        unit_detail_string("want", want);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
}

/* The glyph table is sorted, and figfont_glyph finds every glyph in it. */
static void test_lookup(void)
{
    struct figfont *f = figfont_standard();
    size_t i;
    int ok = 1;

    for (i = 0; i < f->glyph_count; i++) {
        if (i > 0 && f->glyphs[i - 1].code >= f->glyphs[i].code) {
            ok = 0;
        }
        if (figfont_glyph(f, f->glyphs[i].code) != &f->glyphs[i]) {
            ok = 0;
        }
    }
    ok = ok && figfont_glyph(f, 0x10FFFF) == NULL && figfont_glyph(f, 1)
         == NULL;
    unit_check(&u, ok, "the glyphs are sorted by code, one per code, and "
               "figfont_glyph finds each one");
    figfont_free(f);
    figfont_free(NULL);
    diag_finish();
}

/* --- figfont_load -------------------------------------------------------- */

static int load_file(void *arg)
{
    struct figfont *f = figfont_load((const char *)arg, "Mine");

    if (f == NULL) {
        printf("refused\n");
    } else {
        printf("name %s\n", f->name);
        show_font(f, "41");
    }
    figfont_free(f);
    fflush(stdout);
    return diag_finish();
}

static void expect_load(const char *name, const char *path, const char *want,
                        const char *warn)
{
    struct unit_child c;
    int ok;

    unit_run(&c, load_file, (void *)path, 0);
    ok = c.status == 0 && strcmp(c.out, want) == 0
         && strcmp(c.err, warn) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d, want 0", c.status);
        unit_detail_string("got ", c.out);
        unit_detail_string("want", want);
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", warn);
    }
    unit_child_free(&c);
}

/* standard_path is data/standard.flf, which test_embed checks is the
 * built-in font's source. */
static void test_load(const char *standard_path)
{
    size_t n = strlen(standard_path) + 160;
    char *missing = malloc(n);
    char *want_warn = malloc(n);

    if (missing == NULL || want_warn == NULL) {
        perror("test_figfont: malloc");
        exit(2);
    }
    expect_load("figfont_load reads a font file and keeps the name it is "
                "given", standard_path,
                "name Mine\n"
                "flf hardblank U+0024 height 6 baseline 5 max_length 16 "
                "old_layout 15 print_direction 0 full_layout 24463 "
                "codetag_count 229 codetags_read 229 glyphs 324\n"
                "description \"Standard by Glenn Chappell & Ian Chai 3/93 -- "
                "based on Frank's .sig\"\n"
                "U+0041 [     _    ][    / \\   ][   / _ \\  ][  / ___ \\ ]"
                "[ /_/   \\_\\][          ]\n",
                "");

    snprintf(missing, n, "%s.missing", standard_path);
    snprintf(want_warn, n, "marcii: warning: cannot read font file '%s': "
             "%s\n", missing, strerror(ENOENT));
    expect_load("OP-43: a missing font file is a warning", missing,
                "refused\n", want_warn);

    snprintf(want_warn, n, "marcii: warning: cannot read font file '.': "
             "it is not a regular file\n");
    expect_load("OP-75: a folder is not read as a font", ".", "refused\n",
                want_warn);
    free(missing);
    free(want_warn);
}

/* --- Malformed fonts produce a warning instead of a crash ---------------- */

/*
 * Checks what every loaded font promises, touching all its memory so the
 * sanitizers see any fault. Returns 1 when it holds.
 */
static int sound(const struct figfont *f)
{
    unsigned long sum = 0;
    size_t i;
    size_t k;
    int r;

    if (f->height < 1 || f->baseline < 1 || f->baseline > f->height
        || f->glyph_count == 0 || f->description == NULL) {
        return 0;
    }
    sum += strlen(f->description) + strlen(f->name);
    for (i = 0; i < f->glyph_count; i++) {
        const struct figfont_glyph *g = &f->glyphs[i];

        if (i > 0 && f->glyphs[i - 1].code >= g->code) {
            return 0;
        }
        if (g->code > 0x10FFFF || (g->code >= 0xD800 && g->code <= 0xDFFF)) {
            return 0;
        }
        for (r = 0; r < f->height; r++) {
            for (k = 0; k < g->rows[r].len; k++) {
                sum += g->rows[r].chars[k];
            }
        }
    }
    return sum != 1; /* uses sum, so the reads are not optimized away */
}

/*
 * Reads one damaged copy of a font. Prints a line and returns 1 when it is
 * refused without a warning or loads unsound. stderr is a file here
 * (unit_run), so its offset tells whether a warning was printed.
 */
static int try_copy(const char *data, size_t len, const char *what)
{
    off_t before = lseek(STDERR_FILENO, 0, SEEK_CUR);
    char origin[64];
    struct figfont *f;
    int bad = 0;

    /* A new origin each time, so no warning is held back as a repeat. */
    snprintf(origin, sizeof origin, "copy %s", what);
    f = figfont_parse(data, len, "Copy", origin);
    if (f == NULL && lseek(STDERR_FILENO, 0, SEEK_CUR) == before) {
        printf("%s: refused without a warning\n", what);
        bad = 1;
    }
    if (f != NULL && !sound(f)) {
        printf("%s: loaded, but unsound\n", what);
        bad = 1;
    }
    figfont_free(f);
    return bad;
}

/*
 * Reads the first len bytes of font from a copy of exactly that size, so
 * that reading past the end is caught.
 */
static int try_cut(const char *font, size_t len, const char *what)
{
    char *cut = malloc(len == 0 ? 1 : len);
    int bad;

    if (cut == NULL) {
        perror("test_figfont: malloc");
        exit(2);
    }
    memcpy(cut, font, len);
    bad = try_copy(cut, len, what);
    free(cut);
    return bad;
}

/*
 * A small font with every part a font can have: all eight header values,
 * two comment lines, the 102 required characters and code tags in
 * decimal, hexadecimal and octal, with a negative code, a repeated one and
 * code 0. Small, so that every byte of it can be damaged in turn.
 */
static char *small_font(void)
{
    return with_required("flf2a$ 2 1 4 15 2 0 24463 5\n"
                         "A small font\nfor the damage test\n", 2,
                         "0x00A1  hexadecimal\n!$@\n!!@@\n"
                         "0244  octal\no@\no@@\n"
                         "-2  negative\nn@\nn@@\n"
                         "161  a repeat\ni@\ni@@\n"
                         "0  the missing character\n?@\n?@@\n");
}

static int damage(void *arg)
{
    static const unsigned char values[] = {
        0x00, '\t', '\n', '\r', ' ', '$', '-', '0', '9', '@', 'x', 0x7F,
        0xC3, 0xFF,
    };
    char *font = small_font();
    size_t len = strlen(font);
    const char *standard = (const char *)standard_flf;
    char *copy = malloc(len);
    char what[48];
    size_t copies = 0;
    size_t i;
    size_t v;
    int bad = 0;

    (void)arg;
    if (copy == NULL) {
        perror("test_figfont: malloc");
        return 2;
    }
    /* The small font cut short at every byte. */
    for (i = 0; i < len; i++) {
        snprintf(what, sizeof what, "small, cut at %zu", i);
        bad += try_cut(font, i, what);
        copies++;
    }
    /* The small font with each byte changed to each of the values. */
    for (i = 0; i < len; i++) {
        for (v = 0; v < sizeof values; v++) {
            if ((unsigned char)font[i] == values[v]) {
                continue;
            }
            memcpy(copy, font, len);
            copy[i] = (char)values[v];
            snprintf(what, sizeof what, "small, byte %zu = 0x%02X", i,
                     values[v]);
            bad += try_copy(copy, len, what);
            copies++;
        }
    }
    /* The Standard font cut short at the end of each line, and inside it. */
    for (i = 1; i < standard_flf_len; i++) {
        if (standard[i] != '\n') {
            continue;
        }
        snprintf(what, sizeof what, "Standard, cut at %zu", i - 1);
        bad += try_cut(standard, i - 1, what);
        snprintf(what, sizeof what, "Standard, cut at %zu", i + 1);
        bad += try_cut(standard, i + 1, what);
        copies += 2;
    }
    free(copy);
    free(font);
    printf("%zu copies\n", copies);
    fflush(stdout);
    diag_finish();
    return bad != 0;
}

static void test_damage(void)
{
    struct unit_child c;
    size_t lines = 0;
    const char *p;
    int ok;

    unit_run(&c, damage, NULL, 0);
    ok = c.status == 0;
    if (!unit_check(&u, ok, "OP-75: damaged fonts (a small font cut short "
                    "at each byte or with any byte changed, and the "
                    "Standard font cut short at each line) load soundly or "
                    "are refused with a warning, and none crashes")) {
        unit_detail("exit status %d, want 0", c.status);
        unit_detail_string("stdout", c.out);
        for (p = c.err; *p != '\0' && lines < 20; p++) {
            lines += *p == '\n';
        }
        unit_detail("stderr, first lines:\n%.*s", (int)(p - c.err), c.err);
    }
    unit_child_free(&c);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: test_figfont data/standard.flf\n");
        return 2;
    }
    /* As in marcii (OP-71); OP-77 classifies letters in this locale. */
    utf8_init_locale();
    unit_begin(&u, "figfont");
    test_header();
    test_header_refused();
    test_baseline();
    test_rows();
    test_encoding();
    test_early_end();
    test_code_tags();
    test_description();
    test_standard();
    test_lookup();
    test_load(argv[1]);
    test_damage();
    return unit_end(&u);
}
