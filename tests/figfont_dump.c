/*
 * figfont_dump: prints what src/figfont.c reads from font files, for
 * tests/figlet_fonts.sh.
 *
 *   figfont_dump stats FILE    the header's values, one "key: value" a line
 *   figfont_dump codes FILE    the characters the figlet comparison draws,
 *                              one a line, in UTF-8
 *   figfont_dump glyphs FILE   their glyphs, as figlet prints them: one row
 *                              a line, hardblanks as spaces
 *   figfont_dump check FILE... reads each file and prints one line for it,
 *                              then "done"; for fonts that may be broken
 *
 * Warnings go to stderr, as in marcii. stats, codes and glyphs exit with 1
 * when the font does not load; check exits with 0 unless it crashes.
 *
 * The figlet comparison draws each character on a line of its own, so it
 * skips those figlet cannot be given that way: control characters, space
 * and DEL. It also skips glyphs with sub-characters outside ASCII: figlet
 * 2.2.5 reads font rows as UTF-8 and draws a row with an invalid byte, such
 * as term.flf's Latin-1 ones, as empty, where marcii reads Latin-1 (OP-76).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "figfont.h"
#include "utf8.h"

/* Whether the figlet comparison draws glyph g (see above). */
static int compared(const struct figfont_glyph *g, int height)
{
    int r;
    size_t i;

    if (g->code < 33 || (g->code >= 127 && g->code < 160)) {
        return 0;
    }
    for (r = 0; r < height; r++) {
        for (i = 0; i < g->rows[r].len; i++) {
            if (g->rows[r].chars[i] >= 128) {
                return 0;
            }
        }
    }
    return 1;
}

static void put_char(uint32_t c)
{
    char buf[UTF8_MAX];
    size_t n = utf8_encode(c, buf);

    fwrite(buf, 1, n, stdout);
}

/* How many of the 102 required characters the font has. */
static int required(const struct figfont *f)
{
    static const uint32_t deutsch[7] = { 196, 214, 220, 228, 246, 252, 223 };
    uint32_t c;
    int n = 0;
    int i;

    for (c = 32; c <= 126; c++) {
        n += figfont_glyph(f, c) != NULL;
    }
    for (i = 0; i < 7; i++) {
        n += figfont_glyph(f, deutsch[i]) != NULL;
    }
    return n;
}

static void print_stats(const struct figfont *f)
{
    printf("required: %d\n", required(f));
    printf("format: %s\n", f->format == FIGFONT_TLF ? "tlf" : "flf");
    printf("hardblank: U+%04lX\n", (unsigned long)f->hardblank);
    printf("height: %d\n", f->height);
    printf("baseline: %d\n", f->baseline);
    printf("max_length: %d\n", f->max_length);
    printf("old_layout: %d\n", f->old_layout);
    printf("print_direction: %d\n", f->print_direction);
    printf("full_layout: %d\n", f->full_layout);
    printf("codetag_count: %d\n", f->codetag_count);
    printf("codetags_read: %zu\n", f->codetags_read);
    printf("glyphs: %zu\n", f->glyph_count);
    printf("description: %s\n", f->description);
}

static void print_codes(const struct figfont *f)
{
    size_t i;

    for (i = 0; i < f->glyph_count; i++) {
        if (compared(&f->glyphs[i], f->height)) {
            put_char(f->glyphs[i].code);
            putchar('\n');
        }
    }
}

static void print_glyphs(const struct figfont *f)
{
    size_t i;
    size_t k;
    int r;

    for (i = 0; i < f->glyph_count; i++) {
        const struct figfont_glyph *g = &f->glyphs[i];

        if (!compared(g, f->height)) {
            continue;
        }
        for (r = 0; r < f->height; r++) {
            for (k = 0; k < g->rows[r].len; k++) {
                uint32_t c = g->rows[r].chars[k];

                put_char(c == f->hardblank ? ' ' : c);
            }
            putchar('\n');
        }
    }
}

int main(int argc, char **argv)
{
    struct figfont *f;
    int i;

    utf8_init_locale();
    if (argc >= 3 && strcmp(argv[1], "check") == 0) {
        for (i = 2; i < argc; i++) {
            f = figfont_load(argv[i], argv[i]);
            if (f == NULL) {
                printf("%s: not loaded\n", argv[i]);
            } else {
                printf("%s: loaded, %zu glyphs\n", argv[i], f->glyph_count);
            }
            figfont_free(f);
        }
        printf("done\n");
        diag_finish();
        return 0;
    }
    if (argc != 3 || (strcmp(argv[1], "stats") != 0
                      && strcmp(argv[1], "codes") != 0
                      && strcmp(argv[1], "glyphs") != 0)) {
        fprintf(stderr, "usage: figfont_dump stats|codes|glyphs FILE\n"
                        "       figfont_dump check FILE...\n");
        return 2;
    }
    f = figfont_load(argv[2], argv[2]);
    if (f == NULL) {
        diag_finish();
        return 1;
    }
    if (strcmp(argv[1], "stats") == 0) {
        print_stats(f);
    } else if (strcmp(argv[1], "codes") == 0) {
        print_codes(f);
    } else {
        print_glyphs(f);
    }
    figfont_free(f);
    if (fflush(stdout) != 0) {
        perror("figfont_dump");
        return 1;
    }
    return diag_finish();
}
