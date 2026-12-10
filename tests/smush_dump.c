/*
 * smush_dump: draws strings with src/smush.c, for tests/figlet_render.sh.
 *
 *   smush_dump comparable FILE   prints the lines of stdin that the figlet
 *                                comparison can draw in the font FILE
 *   smush_dump draw LAYOUT FILE  draws each line of stdin in the font FILE
 *                                with LAYOUT, which is default, full, kern
 *                                or smush (OP-48), and prints each figure
 *                                as figlet prints it: one row a line,
 *                                hardblanks as spaces
 *
 * figlet draws each line of its input as one figure of the font's height,
 * so the two outputs line up row for row. The comparison can draw a line
 * when it is valid UTF-8 without control characters (figlet drops those,
 * or turns them into spaces or line breaks), and when the font has a glyph
 * for each of its characters whose sub-characters are all ASCII without
 * NUL: figlet 2.2.5 reads a font row with a byte outside UTF-8, such as
 * the Latin-1 ones of term.flf, as empty, where marcii reads Latin-1
 * (OP-76), and it ends a row at a NUL.
 *
 * Warnings go to stderr, as in marcii. Exits with 1 when the font does
 * not load, or when draw is given a line with a character the font lacks.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "arena.h"
#include "diag.h"
#include "figfont.h"
#include "smush.h"
#include "utf8.h"

/* Decodes line, len bytes, into chars. Returns 0 when it is not UTF-8. */
static int decode(const char *line, size_t len, uint32_t *chars, size_t *n)
{
    size_t i = 0;

    *n = 0;
    while (i < len) {
        size_t k;
        uint32_t c = utf8_decode(line + i, len - i, &k);

        if (c == UTF8_INVALID) {
            return 0;
        }
        chars[(*n)++] = c;
        i += k;
    }
    return 1;
}

/* Whether the comparison can draw c in font f (see above). */
static int comparable(const struct figfont *f, uint32_t c)
{
    const struct figfont_glyph *g;
    size_t k;
    int r;

    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
        return 0;
    }
    g = figfont_glyph(f, c);
    if (g == NULL) {
        return 0;
    }
    for (r = 0; r < f->height; r++) {
        for (k = 0; k < g->rows[r].len; k++) {
            if (g->rows[r].chars[k] == 0 || g->rows[r].chars[k] >= 0x80) {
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

/* Draws chars in f with layout and prints the figure. */
static int draw(const struct figfont *f, enum smush_layout layout,
                const uint32_t *chars, size_t n, struct arena *a)
{
    struct smush_figure fig;
    size_t k;
    int r;

    smush_begin(&fig, f, layout, a);
    if (smush_add_chars(&fig, chars, n) < n) {
        fprintf(stderr, "smush_dump: the font has no glyph for a character "
                        "of this line\n");
        return 0;
    }
    for (r = 0; r < fig.height; r++) {
        const uint32_t *row = smush_row(&fig, r);

        for (k = 0; k < fig.width; k++) {
            put_char(row[k] == f->hardblank ? ' ' : row[k]);
        }
        putchar('\n');
    }
    return 1;
}

static int parse_layout(const char *s, enum smush_layout *out)
{
    static const char *const names[] = { "default", "full", "kern",
                                         "smush" };
    static const enum smush_layout layouts[] = { SMUSH_DEFAULT, SMUSH_FULL,
                                                 SMUSH_KERN, SMUSH_SMUSH };
    int i;

    for (i = 0; i < 4; i++) {
        if (strcmp(s, names[i]) == 0) {
            *out = layouts[i];
            return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    enum smush_layout layout = SMUSH_DEFAULT;
    struct figfont *f;
    struct arena a;
    char *line = NULL;
    size_t line_cap = 0;
    uint32_t *chars = NULL;
    size_t chars_cap = 0;
    ssize_t len;
    int ok = 1;
    int is_draw;

    utf8_init_locale();
    is_draw = argc == 4 && strcmp(argv[1], "draw") == 0;
    if (!(argc == 3 && strcmp(argv[1], "comparable") == 0)
        && !(is_draw && parse_layout(argv[2], &layout))) {
        fprintf(stderr, "usage: smush_dump comparable FILE\n"
                        "       smush_dump draw default|full|kern|smush "
                        "FILE\n");
        return 2;
    }
    f = figfont_load(argv[argc - 1], argv[argc - 1]);
    if (f == NULL) {
        diag_finish();
        return 1;
    }
    arena_init(&a);
    while (ok && (len = getline(&line, &line_cap, stdin)) >= 0) {
        size_t n;
        size_t i;
        int keep;

        if (len > 0 && line[len - 1] == '\n') {
            len--;
        }
        /* A line never has more characters than bytes. */
        if ((size_t)len + 1 > chars_cap) {
            chars_cap = (size_t)len + 1;
            free(chars);
            chars = malloc(chars_cap * sizeof *chars);
            if (chars == NULL) {
                diag_out_of_memory();
            }
        }
        keep = decode(line, (size_t)len, chars, &n);
        if (is_draw) {
            if (!keep) {
                fprintf(stderr, "smush_dump: a line is not UTF-8\n");
                ok = 0;
            } else {
                ok = draw(f, layout, chars, n, &a);
            }
            arena_free(&a);
            continue;
        }
        for (i = 0; keep && i < n; i++) {
            keep = comparable(f, chars[i]);
        }
        if (keep) {
            fwrite(line, 1, (size_t)len, stdout);
            putchar('\n');
        }
    }
    free(line);
    free(chars);
    arena_free(&a);
    figfont_free(f);
    if (fflush(stdout) != 0) {
        perror("smush_dump");
        ok = 0;
    }
    if (diag_finish() != 0 || !ok) {
        return 1;
    }
    return 0;
}
