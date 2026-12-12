/*
 * Unit tests for src/output.c: rows of cells to plain text and to color,
 * downgrading colors, the -o file and pauses (SPEC.md § Color and output;
 * § Directives, pause; OP-10, OP-24, OP-31, OP-32, OP-64, OP-144, OP-150,
 * OP-154, OP-155, OP-164).
 *
 * A case writes rows through the sink that the layout uses, to temporary
 * files, and compares what was written with what it expects. A pause
 * writes to a pseudo-terminal this program opens itself. Cases that print
 * an error, or press Ctrl+C, run in a child process, so the real stderr
 * is checked.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#include "diag.h"
#include "layout.h"
#include "output.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* The temporary folder for the -o files. */
static char tmp[256];

/* ------------------------------------------------------------------ */
/* Downgrading colors (OP-10, OP-150).                                  */

static struct theme_color color(enum theme_color_kind kind, uint32_t value)
{
    struct theme_color c;

    c.kind = kind;
    c.value = value;
    return c;
}

static void expect_downgrade(struct theme_color c, enum term_depth depth,
                             struct theme_color want, const char *name)
{
    struct theme_color got = output_downgrade(c, depth);

    if (!unit_check(&u, got.kind == want.kind && got.value == want.value,
                    "%s", name)) {
        unit_detail("got kind %d value 0x%lx, want kind %d value 0x%lx",
                    (int)got.kind, (unsigned long)got.value, (int)want.kind,
                    (unsigned long)want.value);
    }
}

#define NAMED(v) color(THEME_COLOR_NAMED, (v))
#define INDEX(v) color(THEME_COLOR_INDEX, (v))
#define RGB(v) color(THEME_COLOR_RGB, (v))

static void test_downgrade(void)
{
    expect_downgrade(color(THEME_COLOR_UNSET, 0), TERM_DEPTH_16,
                     color(THEME_COLOR_UNSET, 0),
                     "OP-10: no color stays no color");
    expect_downgrade(NAMED(9), TERM_DEPTH_RGB, NAMED(9),
                     "OP-10, OP-150: a named color stays named in 24-bit "
                     "color");
    expect_downgrade(NAMED(14), TERM_DEPTH_256, NAMED(14),
                     "OP-10, OP-150: a named color stays named in 256 "
                     "colors");
    expect_downgrade(NAMED(1), TERM_DEPTH_16, NAMED(1),
                     "OP-10: a named color stays named in 16 colors");

    expect_downgrade(INDEX(200), TERM_DEPTH_RGB, INDEX(200),
                     "OP-10: an index stays an index in 24-bit color");
    expect_downgrade(INDEX(200), TERM_DEPTH_256, INDEX(200),
                     "OP-10: an index stays an index in 256 colors");
    expect_downgrade(INDEX(5), TERM_DEPTH_16, NAMED(5),
                     "OP-150: in 16 colors, indexes 0 to 15 are the named "
                     "colors with their numbers");
    expect_downgrade(INDEX(196), TERM_DEPTH_16, NAMED(9),
                     "OP-150: in 16 colors, index 196 (#ff0000) is "
                     "bright_red");
    expect_downgrade(INDEX(244), TERM_DEPTH_16, NAMED(8),
                     "OP-150: in 16 colors, index 244 (#808080) is "
                     "bright_black (#7f7f7f)");
    expect_downgrade(INDEX(16), TERM_DEPTH_16, NAMED(0),
                     "OP-150: in 16 colors, index 16 (#000000) is black");
    expect_downgrade(INDEX(231), TERM_DEPTH_16, NAMED(15),
                     "OP-150: in 16 colors, index 231 (#ffffff) is "
                     "bright_white");
    expect_downgrade(INDEX(33), TERM_DEPTH_16, NAMED(6),
                     "OP-150: in 16 colors, index 33 (#0087ff) is the "
                     "nearest in red, green and blue: cyan (#00cdcd)");

    expect_downgrade(RGB(0x123456), TERM_DEPTH_RGB, RGB(0x123456),
                     "OP-10: #RRGGBB stays 24-bit in 24-bit color");
    expect_downgrade(RGB(0xff0000), TERM_DEPTH_256, INDEX(196),
                     "OP-150: in 256 colors, #ff0000 is index 196");
    expect_downgrade(RGB(0x202020), TERM_DEPTH_256, INDEX(234),
                     "OP-150: in 256 colors, #202020 is the gray index 234 "
                     "(#1c1c1c)");
    expect_downgrade(RGB(0x808080), TERM_DEPTH_256, INDEX(244),
                     "OP-150: in 256 colors, #808080 is index 244");
    expect_downgrade(RGB(0xff8000), TERM_DEPTH_256, INDEX(208),
                     "OP-150: in 256 colors, #ff8000 is index 208 "
                     "(#ff8700)");
    expect_downgrade(RGB(0x000000), TERM_DEPTH_256, INDEX(16),
                     "OP-150: in 256 colors, #000000 is index 16, never 0, "
                     "whose look the terminal sets");
    expect_downgrade(RGB(0xffffff), TERM_DEPTH_256, INDEX(231),
                     "OP-150: in 256 colors, #ffffff is index 231, never 15");
    expect_downgrade(RGB(0xff0000), TERM_DEPTH_16, NAMED(9),
                     "OP-150: in 16 colors, #ff0000 is bright_red");
    expect_downgrade(RGB(0x202020), TERM_DEPTH_16, NAMED(0),
                     "OP-150: in 16 colors, #202020 is black");
    expect_downgrade(RGB(0xc0c0c0), TERM_DEPTH_16, NAMED(7),
                     "OP-150: in 16 colors, #c0c0c0 is white (#e5e5e5)");
    expect_downgrade(RGB(0x0000ff), TERM_DEPTH_16, NAMED(4),
                     "OP-150: in 16 colors, #0000ff is blue (#0000ee)");
    expect_downgrade(RGB(0x5f87ff), TERM_DEPTH_16, NAMED(12),
                     "OP-150: in 16 colors, #5f87ff is bright_blue "
                     "(#5c5cff)");
    expect_downgrade(RGB(0xff8000), TERM_DEPTH_16, NAMED(3),
                     "OP-150: in 16 colors, #ff8000 is the nearest: yellow "
                     "(#cdcd00)");
}

/* ------------------------------------------------------------------ */
/* Rows.                                                                */

static struct style style_of(struct theme_color fg, struct theme_color bg,
                             unsigned attributes)
{
    struct style st;

    memset(&st, 0, sizeof st);
    st.key = "test";
    st.color = fg;
    st.background = bg;
    st.attributes = attributes;
    return st;
}

#define NONE color(THEME_COLOR_UNSET, 0)

/* Reads the whole of fp, from its start, into a string to free. */
static char *slurp(FILE *fp)
{
    char *buf = NULL;
    size_t len = 0;
    size_t cap = 0;
    int c;

    fflush(fp);
    rewind(fp);
    while ((c = getc(fp)) != EOF) {
        if (len + 1 >= cap) {
            cap = cap == 0 ? 256 : cap * 2;
            buf = realloc(buf, cap);
            if (buf == NULL) {
                abort();
            }
        }
        buf[len++] = (char)c;
    }
    if (buf == NULL) {
        buf = malloc(1);
        if (buf == NULL) {
            abort();
        }
    }
    buf[len] = '\0';
    return buf;
}

#define MAX_CELLS 64

/*
 * The cells of the UTF-8 text, one per character, the one at i in
 * styles[i]; "\x02" is the second column of a wide character.
 */
static size_t cells_of(const char *text, const struct style *const *styles,
                       struct layout_cell *cells)
{
    size_t len = strlen(text);
    size_t i = 0;
    size_t n = 0;

    while (i < len && n < MAX_CELLS) {
        size_t k;
        uint32_t c;

        if (text[i] == '\x02') {
            c = RENDER_TAIL;
            k = 1;
        } else {
            c = utf8_decode(text + i, len - i, &k);
        }
        cells[n].ch = c;
        cells[n].marks = NULL;
        cells[n].style = styles != NULL ? styles[n] : NULL;
        n++;
        i += k;
    }
    return n;
}

/*
 * Writes the row cells[0 .. n) through a sink, to a stream in color or
 * not, at depth, and checks what it wrote.
 */
static void expect_cells(int in_color, enum term_depth depth,
                         const struct layout_cell *cells, size_t n,
                         const char *want, const char *name)
{
    struct layout_sink sink;
    struct output o;
    FILE *fp = tmpfile();
    char *got;

    if (fp == NULL) {
        unit_check(&u, 0, "%s: tmpfile: %s", name, strerror(errno));
        return;
    }
    output_open(&o, fp, in_color, depth);
    output_sink(&o, &sink);
    sink.row(sink.ctx, cells, n);
    output_close(&o);
    got = slurp(fp);
    unit_check_string(&u, got, want, name);
    free(got);
    fclose(fp);
}

/* expect_cells for the row text, its cell i in styles[i]. */
static void expect_row(int in_color, enum term_depth depth, const char *text,
                       const struct style *const *styles, const char *want,
                       const char *name)
{
    struct layout_cell cells[MAX_CELLS];
    size_t n = cells_of(text, styles, cells);

    expect_cells(in_color, depth, cells, n, want, name);
}

static void test_plain_rows(void)
{
    struct style red = style_of(NAMED(1), NONE, 0);
    const struct style *reds[] = { &red, &red, &red, &red, &red };

    expect_row(0, TERM_DEPTH_16, "", NULL, "\n",
               "a row of no cells is a newline");
    expect_row(0, TERM_DEPTH_16, "ab  c   ", NULL, "ab  c\n",
               "OP-144: a row of plain text ends at its last cell that "
               "shows");
    expect_row(0, TERM_DEPTH_16, "     ", NULL, "\n",
               "OP-144: a row of blanks is a newline");
    expect_row(0, TERM_DEPTH_16, "\xe4\xb8\x80\x02x", NULL,
               "\xe4\xb8\x80x\n",
               "OP-71: the second column of a wide character prints "
               "nothing");
    {
        struct layout_cell cells[MAX_CELLS];
        size_t n = cells_of("ex ", NULL, cells);

        cells[0].marks = "\xcc\x81";
        expect_cells(0, TERM_DEPTH_16, cells, n, "e\xcc\x81x\n",
                     "OP-144: marks print after their cell's character");
        cells[1].ch = ' ';
        cells[1].marks = "\xcc\x81";
        expect_cells(0, TERM_DEPTH_16, cells, n, "e\xcc\x81 \xcc\x81\n",
                     "OP-144: a blank with marks on it shows");
    }
    expect_row(0, TERM_DEPTH_16, "ab", reds, "ab\n",
               "OP-32: with color off, a styled row has no escape codes");
}

static void test_color_rows(void)
{
    struct style red = style_of(NAMED(1), NONE, 0);
    struct style bright = style_of(NAMED(14), NAMED(9), 0);
    struct style on_blue = style_of(NONE, NAMED(4), 0);
    struct style all = style_of(NONE, NONE,
                                THEME_ATTR_BOLD | THEME_ATTR_DIM
                                    | THEME_ATTR_ITALIC
                                    | THEME_ATTR_UNDERLINE
                                    | THEME_ATTR_REVERSE);
    struct style bold_red = style_of(NAMED(1), NONE, THEME_ATTR_BOLD);
    struct style underline = style_of(NONE, NONE, THEME_ATTR_UNDERLINE);
    struct style reverse = style_of(NONE, NONE, THEME_ATTR_REVERSE);
    struct style italic = style_of(NONE, NONE, THEME_ATTR_ITALIC);
    struct style rgb = style_of(RGB(0x123456), RGB(0xff8000), 0);
    struct style index = style_of(INDEX(200), INDEX(17), 0);

    {
        const struct style *s[] = { &red, &red, NULL };

        expect_row(1, TERM_DEPTH_16, "abc", s, "\033[31mab\033[0mc\n",
                   "OP-10, OP-32: a named color is 30 to 37, and the codes "
                   "reset where it ends");
    }
    {
        const struct style *s[] = { &bright };

        expect_row(1, TERM_DEPTH_16, "a", s, "\033[96;101ma\033[0m\n",
                   "OP-10: bright colors are 90 to 97, and 100 to 107 for "
                   "a background");
    }
    {
        const struct style *s[] = { &red, &on_blue };

        expect_row(1, TERM_DEPTH_16, "ab", s,
                   "\033[31ma\033[0;44mb\033[0m\n",
                   "OP-10: from one color to another, the codes reset, "
                   "then give the new look whole");
    }
    {
        const struct style *s[] = { &all };

        expect_row(1, TERM_DEPTH_16, "a", s, "\033[1;2;3;4;7ma\033[0m\n",
                   "OP-10: the attributes bold, dim, italic, underline and "
                   "reverse are 1, 2, 3, 4 and 7");
    }
    {
        const struct style *s[] = { &bold_red, &bold_red };

        expect_row(1, TERM_DEPTH_16, "ab", s, "\033[1;31mab\033[0m\n",
                   "OP-10: attributes come before colors in one code");
    }
    {
        const struct style *s[] = { &rgb };

        expect_row(1, TERM_DEPTH_RGB, "a", s,
                   "\033[38;2;18;52;86;48;2;255;128;0ma\033[0m\n",
                   "OP-10: #RRGGBB is 38;2;R;G;B, and 48;2;R;G;B for a "
                   "background, in 24-bit color");
        expect_row(1, TERM_DEPTH_256, "a", s,
                   "\033[38;5;23;48;5;208ma\033[0m\n",
                   "OP-10, OP-150: #RRGGBB is downgraded to an index in "
                   "256 colors: #123456 to 23 (#005f5f), #ff8000 to 208");
        expect_row(1, TERM_DEPTH_16, "a", s, "\033[30;43ma\033[0m\n",
                   "OP-10, OP-150: #RRGGBB is downgraded to a named color "
                   "in 16 colors: #123456 to black, #ff8000 to yellow");
    }
    {
        const struct style *s[] = { &index };

        expect_row(1, TERM_DEPTH_256, "a", s,
                   "\033[38;5;200;48;5;17ma\033[0m\n",
                   "OP-10: an index is 38;5;N, and 48;5;N for a "
                   "background");
        expect_row(1, TERM_DEPTH_16, "a", s, "\033[95;40ma\033[0m\n",
                   "OP-10, OP-150: an index is downgraded to a named color "
                   "in 16 colors: 200 (#ff00d7) to bright_magenta, 17 "
                   "(#00005f) to black");
    }
    {
        const struct style *s[] = { &on_blue, &on_blue, &on_blue };

        expect_row(1, TERM_DEPTH_16, "a  ", s, "\033[44ma  \033[0m\n",
                   "OP-155: in color, blanks with a background end the row "
                   "too");
        expect_row(0, TERM_DEPTH_16, "a  ", s, "a\n",
                   "OP-144, OP-155: in plain text, they do not");
    }
    {
        const struct style *s[] = { &reverse, &reverse };

        expect_row(1, TERM_DEPTH_16, "a ", s, "\033[7ma \033[0m\n",
                   "OP-155: a reversed blank shows, so it ends the row");
    }
    {
        const struct style *s[] = { &italic, &italic, &red };

        expect_row(1, TERM_DEPTH_16, "a  ", s, "\033[3ma\033[0m\n",
                   "OP-155: blanks that show no color are left out at the "
                   "end of the row");
    }
    {
        const struct style *s[] = { &red, NULL, NULL, &red };

        expect_row(1, TERM_DEPTH_16, "a  b", s, "\033[31ma  b\033[0m\n",
                   "blanks that show no color take no codes, so words of "
                   "one look keep it across them");
    }
    {
        const struct style *s[] = { &underline, NULL, NULL };

        expect_row(1, TERM_DEPTH_16, "a b", s, "\033[4ma\033[0m b\n",
                   "OP-155: a blank after an underlined cell is not "
                   "underlined");
    }
    {
        const struct style *s[] = { NULL, NULL, &red };

        expect_row(1, TERM_DEPTH_16, "  a", s, "  \033[31ma\033[0m\n",
                   "blanks with no style before a color take no codes");
    }
    {
        const struct style *s[] = { &red, &red, &red };

        expect_row(1, TERM_DEPTH_16, "\xe4\xb8\x80\x02x", s,
                   "\033[31m\xe4\xb8\x80x\033[0m\n",
                   "OP-71: a wide character keeps its look over both "
                   "columns");
    }
}

/* ------------------------------------------------------------------ */
/* The -o file (OP-31, OP-154).                                         */

static void write_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "w");

    if (fp == NULL) {
        perror(path);
        exit(1);
    }
    fputs(text, fp);
    fclose(fp);
}

static char *read_file(const char *path)
{
    FILE *fp = fopen(path, "r");
    char *text;

    if (fp == NULL) {
        text = malloc(sizeof "(missing)");
        if (text == NULL) {
            abort();
        }
        strcpy(text, "(missing)");
        return text;
    }
    text = slurp(fp);
    fclose(fp);
    return text;
}

static void path_in_tmp(char *buf, size_t size, const char *name)
{
    snprintf(buf, size, "%s/%s", tmp, name);
}

/* Writes rows through o: a red "Hi", a gap, then "there" on blue. */
static void write_rows(struct output *o)
{
    static struct style red;
    static struct style on_blue;
    const struct style *s1[] = { &red, &red };
    const struct style *s2[] = { &on_blue, &on_blue, &on_blue, &on_blue,
                                 &on_blue, &on_blue, &on_blue };
    struct layout_cell cells[MAX_CELLS];
    struct layout_sink sink;
    size_t n;

    red = style_of(NAMED(1), NONE, 0);
    on_blue = style_of(NONE, NAMED(4), 0);
    output_sink(o, &sink);
    n = cells_of("Hi", s1, cells);
    sink.row(sink.ctx, cells, n);
    sink.row(sink.ctx, NULL, 0);
    n = cells_of("there  ", s2, cells);
    sink.row(sink.ctx, cells, n);
}

static void test_file(void)
{
    char path[512];
    struct output o;
    FILE *term = tmpfile();
    char *got;
    int ok;

    if (term == NULL) {
        unit_check(&u, 0, "tmpfile: %s", strerror(errno));
        return;
    }
    path_in_tmp(path, sizeof path, "out.txt");
    write_file(path, "old text, longer than what replaces it\n"
                     "and a second line\n");
    output_open(&o, term, 1, TERM_DEPTH_16);
    ok = output_file(&o, path, NULL, 0);
    unit_check(&u, ok, "OP-31: the -o file opens");
    write_rows(&o);
    unit_check_long(&u, output_close(&o), 1, "the -o file closes");
    got = read_file(path);
    unit_check_string(&u, got, "Hi\n\nthere\n",
                      "OP-31: the -o file is overwritten and holds no "
                      "color codes; OP-144: its rows end at the last cell "
                      "that shows");
    free(got);
    got = slurp(term);
    unit_check_string(&u, got,
                      "\033[31mHi\033[0m\n\n\033[44mthere  \033[0m\n",
                      "OP-32: the terminal gets the same rows in color");
    free(got);
    fclose(term);

    /* Several inputs go into the file as one stream. */
    term = tmpfile();
    if (term == NULL) {
        unit_check(&u, 0, "tmpfile: %s", strerror(errno));
        return;
    }
    output_open(&o, term, 0, TERM_DEPTH_16);
    output_file(&o, path, NULL, 0);
    write_rows(&o);
    write_rows(&o);
    output_close(&o);
    got = read_file(path);
    unit_check_string(&u, got, "Hi\n\nthere\nHi\n\nthere\n",
                      "OP-31: the -o file gets every row as one stream");
    free(got);
    fclose(term);
}

/* A child that opens the -o file arg, an input too; returns diag's code. */
struct file_case {
    const char *path;
    const char *const *inputs;
    size_t ninputs;
    const char *stdin_path; /* opened as standard input, or NULL */
};

static int open_file_child(void *arg)
{
    const struct file_case *fc = arg;
    struct output o;
    FILE *term = tmpfile();
    int ok;

    if (term == NULL) {
        perror("tmpfile");
        return 99;
    }
    if (fc->stdin_path != NULL
        && freopen(fc->stdin_path, "r", stdin) == NULL) {
        perror(fc->stdin_path);
        return 99;
    }
    output_open(&o, term, 0, TERM_DEPTH_16);
    ok = output_file(&o, fc->path, fc->inputs, fc->ninputs);
    if (ok) {
        write_rows(&o);
    }
    output_close(&o);
    fclose(term);
    printf("ok=%d\n", ok);
    return diag_finish();
}

static void expect_open(const char *name, const struct file_case *fc,
                        int status, const char *out, const char *err)
{
    struct unit_child c;
    int ok;

    unit_run(&c, open_file_child, (void *)fc, 0);
    ok = c.status == status && strcmp(c.out, out) == 0
         && strcmp(c.err, err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d, want %d", c.status, status);
        unit_detail_string("stdout     ", c.out);
        unit_detail_string("want stdout", out);
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", err);
    }
    unit_child_free(&c);
}

static void test_file_errors(void)
{
    char input[512];
    char link[512];
    char missing[512];
    char want_err[1100];
    struct file_case fc;
    const char *inputs[3];
    char *got;

    path_in_tmp(input, sizeof input, "notes.md");
    path_in_tmp(link, sizeof link, "notes-link.md");
    write_file(input, "# Notes\n");
    unlink(link);
    if (symlink("notes.md", link) != 0) {
        perror(link);
    }

    inputs[0] = "first.md";
    inputs[1] = input;
    fc.path = input;
    fc.inputs = inputs;
    fc.ninputs = 2;
    fc.stdin_path = NULL;
    snprintf(want_err, sizeof want_err,
             "marcii: cannot write %s: it is also an input file\n", input);
    expect_open("OP-154: an -o file that is an input file is an error, "
                "exit 1",
                &fc, 1, "ok=0\n", want_err);
    got = read_file(input);
    unit_check_string(&u, got, "# Notes\n",
                      "OP-154: the input file named by -o is left alone");
    free(got);

    inputs[0] = link;
    fc.path = input;
    fc.ninputs = 1;
    expect_open("OP-154: an -o file that is an input file under another "
                "name, through a link, is an error too",
                &fc, 1, "ok=0\n", want_err);

    inputs[0] = "-";
    fc.ninputs = 1;
    fc.stdin_path = input;
    expect_open("OP-154: an -o file that is standard input, when - is an "
                "input file, is an error",
                &fc, 1, "ok=0\n", want_err);
    fc.stdin_path = NULL;

    inputs[0] = "/dev/null";
    fc.path = "/dev/null";
    fc.ninputs = 1;
    expect_open("OP-154: a file that is not a regular one, such as "
                "/dev/null, may be both, since nothing empties it",
                &fc, 0, "ok=1\n", "");

    path_in_tmp(missing, sizeof missing, "no/such/folder/out.txt");
    fc.path = missing;
    fc.ninputs = 0;
    snprintf(want_err, sizeof want_err,
             "marcii: cannot write %s: No such file or directory\n",
             missing);
    expect_open("OP-154: an -o file that cannot be opened is an error, "
                "exit 1",
                &fc, 1, "ok=0\n", want_err);
    got = read_file(input);
    unit_check_string(&u, got, "# Notes\n",
                      "OP-154: the inputs are untouched");
    free(got);
    unlink(link);
    unlink(input);
}

/* Writes rows to a standard output that cannot be written. */
static int failed_term_child(void *arg)
{
    const char *path = arg;
    struct output o;
    FILE *bad = fopen("/dev/null", "r");

    if (bad == NULL) {
        perror("/dev/null");
        return 99;
    }
    output_open(&o, bad, 0, TERM_DEPTH_16);
    if (path != NULL && !output_file(&o, path, NULL, 0)) {
        return 98;
    }
    write_rows(&o);
    printf("failed=%d\n", output_failed(&o));
    output_close(&o);
    fclose(bad);
    return diag_finish();
}

static void test_failures(void)
{
    char path[512];
    struct unit_child c;
    char *got;

    unit_run(&c, failed_term_child, NULL, 0);
    if (!unit_check(&u,
                    c.status == 1 && strcmp(c.out, "failed=1\n") == 0
                        && strncmp(c.err, "marcii: write error: ", 21) == 0
                        && strchr(c.err, '\n') == c.err + strlen(c.err) - 1,
                    "a write error on standard output is reported once, "
                    "exit 1, and with no -o file rendering may stop")) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("stdout", c.out);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);

    path_in_tmp(path, sizeof path, "copy.txt");
    unit_run(&c, failed_term_child, path, 0);
    if (!unit_check(&u,
                    c.status == 1 && strcmp(c.out, "failed=0\n") == 0
                        && strncmp(c.err, "marcii: write error: ", 21) == 0,
                    "OP-154: with an -o file, a write error on standard "
                    "output leaves the file to be written")) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("stdout", c.out);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
    got = read_file(path);
    unit_check_string(&u, got, "Hi\n\nthere\n",
                      "OP-154: the -o file still gets every row");
    free(got);
    unlink(path);
}

/* ------------------------------------------------------------------ */
/* Pauses (OP-24, OP-64, OP-164).                                       */

static void expect_prompt_rows(const size_t *widths, size_t n, int columns,
                               size_t want, const char *name)
{
    struct layout_row lines[8];
    size_t i;

    for (i = 0; i < n; i++) {
        lines[i].cells = NULL;
        lines[i].n = widths[i];
    }
    unit_check_long(&u, (long)output_prompt_rows(lines, n, columns),
                    (long)want, name);
}

static void test_prompt_rows(void)
{
    static const size_t one[] = { 14 };
    static const size_t two[] = { 14, 0 };
    static const size_t wrapped[] = { 36, 20, 4 };
    static const size_t last_wrapped[] = { 41 };
    static const size_t twice[] = { 40 };
    static const size_t unknown[] = { 100, 3 };

    expect_prompt_rows(one, 0, 80, 0, "OP-164: no prompt reaches no row");
    expect_prompt_rows(one, 1, 80, 0,
                       "OP-164: a prompt of one line reaches no row above "
                       "the cursor's");
    expect_prompt_rows(two, 2, 80, 1,
                       "OP-164: each line above the cursor's takes a row, an "
                       "empty one too");
    expect_prompt_rows(wrapped, 3, 20, 3,
                       "OP-164: a line the terminal wraps takes a row for "
                       "each width it fills; one exactly as wide takes one");
    expect_prompt_rows(last_wrapped, 1, 20, 2,
                       "OP-164: the cursor's line, wrapped, reaches up the "
                       "rows above its last");
    expect_prompt_rows(twice, 1, 20, 1,
                       "OP-164: a line twice as wide as the terminal takes "
                       "two rows, the cursor waiting at the last column");
    expect_prompt_rows(unknown, 2, 0, 1,
                       "OP-164: with no width known, each line is one row");
}

/* A terminal for a pause: both sides, and a stream on the terminal side. */
struct pause_pty {
    int master;
    int fd;
    FILE *fp;
};

/*
 * Opens a pseudo-terminal 20 columns wide that neither echoes what is
 * typed nor changes what is written. Returns 1, or 0 after printing why.
 */
static int open_pause_pty(struct pause_pty *pp)
{
    struct winsize ws;
    struct termios tio;
    const char *name;

    pp->master = posix_openpt(O_RDWR | O_NOCTTY);
    if (pp->master < 0 || grantpt(pp->master) != 0
        || unlockpt(pp->master) != 0
        || (name = ptsname(pp->master)) == NULL) {
        printf("cannot open a pseudo-terminal: %s\n", strerror(errno));
        return 0;
    }
    pp->fd = open(name, O_RDWR | O_NOCTTY);
    if (pp->fd < 0 || tcgetattr(pp->fd, &tio) != 0) {
        printf("%s: %s\n", name, strerror(errno));
        return 0;
    }
    tio.c_oflag &= ~(tcflag_t)OPOST;
    tio.c_lflag &= ~(tcflag_t)(ECHO | ECHONL);
    tio.c_lflag |= ICANON;
    memset(&ws, 0, sizeof ws);
    ws.ws_col = 20;
    ws.ws_row = 24;
    if (tcsetattr(pp->fd, TCSANOW, &tio) != 0
        || ioctl(pp->fd, TIOCSWINSZ, &ws) != 0) {
        printf("setting up %s: %s\n", name, strerror(errno));
        return 0;
    }
    pp->fp = fdopen(dup(pp->fd), "w");
    if (pp->fp == NULL) {
        printf("fdopen: %s\n", strerror(errno));
        return 0;
    }
    return 1;
}

/*
 * What the terminal was given, read from its other side into buf until
 * nothing more comes for a tenth of a second.
 */
static void read_written(int master, char *buf, size_t size)
{
    size_t len = 0;

    while (len + 1 < size) {
        struct pollfd p;
        ssize_t n;

        p.fd = master;
        p.events = POLLIN;
        p.revents = 0;
        if (poll(&p, 1, 100) <= 0) {
            break;
        }
        n = read(master, buf + len, size - 1 - len);
        if (n <= 0) {
            break;
        }
        len += (size_t)n;
    }
    buf[len] = '\0';
}

/* Prints what the terminal was given, with escapes for what is unseen. */
static void print_written(int master)
{
    char buf[256];
    size_t i;

    read_written(master, buf, sizeof buf);
    for (i = 0; buf[i] != '\0'; i++) {
        if (buf[i] == '\n') {
            fputs("\\n", stdout);
        } else if (buf[i] == '\r') {
            fputs("\\r", stdout);
        } else if (buf[i] == '\033') {
            fputs("\\e", stdout);
        } else {
            putchar(buf[i]);
        }
    }
    putchar('\n');
}

/* How a pause case is set up. */
struct pause_case {
    int terminal;  /* standard output is the terminal, not a file */
    int has_tty;   /* there is a /dev/tty to read keys from */
    int static_mode;
    const char *keys; /* typed ahead */
    int pauses;       /* how many pauses */
};

/*
 * Pauses with the prompt "Press" over an empty line, as pc says, then
 * prints "done" and what the terminal was given.
 */
static int pause_child(void *arg)
{
    const struct pause_case *pc = arg;
    struct pause_pty pp;
    struct term_tty tty;
    struct output o;
    struct layout_sink sink;
    struct layout_cell cells[MAX_CELLS];
    struct layout_row lines[2];
    FILE *fp;
    int i;

    if (!open_pause_pty(&pp)) {
        return 1;
    }
    fp = pc->terminal ? pp.fp : tmpfile();
    if (fp == NULL) {
        printf("tmpfile: %s\n", strerror(errno));
        return 1;
    }
    if (pc->keys != NULL) {
        if (write(pp.master, pc->keys, strlen(pc->keys))
            != (ssize_t)strlen(pc->keys)) {
            printf("write: %s\n", strerror(errno));
            return 1;
        }
    }
    term_tty_use(&tty, pc->has_tty ? pp.fd : -1);
    output_open(&o, fp, 0, TERM_DEPTH_16);
    output_pauses(&o, &tty, pc->static_mode);
    output_sink(&o, &sink);
    lines[0].cells = cells;
    lines[0].n = cells_of("Press", NULL, cells);
    lines[1].cells = NULL;
    lines[1].n = 0;
    for (i = 0; i < pc->pauses; i++) {
        sink.pause(sink.ctx, lines, 2);
    }
    output_close(&o);
    printf("done ");
    print_written(pp.master);
    return diag_finish();
}

/* Runs a pause case in a child process and checks what it did. */
static void expect_pause(const struct pause_case *pc, int status,
                         const char *out, const char *err,
                         const char *name)
{
    struct unit_child c;

    unit_run(&c, pause_child, (void *)pc, 0);
    if (!unit_check(&u,
                    c.status == status && strcmp(c.out, out) == 0
                        && strcmp(c.err, err) == 0,
                    "%s", name)) {
        unit_detail("exit status %d, want %d", c.status, status);
        unit_detail_string("stdout     ", c.out);
        unit_detail_string("want stdout", out);
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", err);
    }
    unit_child_free(&c);
}

/* What a Ctrl+C case wrote, read by its parent from the same terminal. */
static int interrupted_pause_child(void *arg)
{
    struct pause_pty *pp = arg;
    struct term_tty tty;
    struct output o;
    struct layout_sink sink;
    struct layout_cell cells[MAX_CELLS];
    struct layout_row line;

    term_catch_interrupt();
    raise(SIGINT);
    term_tty_use(&tty, pp->fd);
    output_open(&o, pp->fp, 0, TERM_DEPTH_16);
    output_pauses(&o, &tty, 0);
    output_sink(&o, &sink);
    line.cells = cells;
    line.n = cells_of("Press", NULL, cells);
    sink.pause(sink.ctx, &line, 1);
    printf("not ended\n");
    return 0;
}

static void test_pauses(void)
{
    static const struct pause_case on_terminal = { 1, 1, 0, " ", 1 };
    static const struct pause_case to_file = { 0, 1, 0, NULL, 1 };
    static const struct pause_case static_mode = { 1, 1, 1, NULL, 1 };
    static const struct pause_case no_tty = { 1, 0, 0, NULL, 2 };
    struct pause_pty pp;
    struct unit_child c;
    char got[64];

    expect_pause(&on_terminal, 0, "done Press\\n\\r\\e[1A\\e[J\n", "",
                 "OP-24, OP-164: on a terminal, a pause shows its prompt, "
                 "waits for a key, typed ahead here, then erases the prompt");
    expect_pause(&to_file, 0, "done \n", "",
                 "OP-24: a pause is skipped when output is not a terminal");
    expect_pause(&static_mode, 0, "done \n", "",
                 "OP-64: --static skips a pause on a terminal");
    expect_pause(&no_tty, 0, "done \n",
                 "marcii: warning: cannot pause without a terminal to read "
                 "keys from; skipping pauses\n",
                 "OP-164: with no /dev/tty to read keys from, pauses are "
                 "skipped, with one warning");

    if (!open_pause_pty(&pp)) {
        unit_check(&u, 0, "a pseudo-terminal for Ctrl+C while paused");
        return;
    }
    unit_run(&c, interrupted_pause_child, &pp, 0);
    fflush(pp.fp);
    if (!unit_check(&u, c.status == 130 && c.out[0] == '\0'
                            && c.err[0] == '\0',
                    "OP-74: Ctrl+C while paused ends the run at once with "
                    "code 130")) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("stdout", c.out);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
    read_written(pp.master, got, sizeof got);
    unit_check_string(&u, got, "Press\r\033[J",
                      "OP-164: Ctrl+C while paused erases the prompt first");
    fclose(pp.fp);
    close(pp.fd);
    close(pp.master);
}

/*
 * Makes tmp in $TMPDIR or /tmp. mkdtemp is POSIX, but macOS declares it
 * only outside strict POSIX mode, so this tries names made of the process
 * ID and a counter. Returns 1, or 0 after saying why.
 */
static int make_tmp(void)
{
    const char *base = getenv("TMPDIR");
    size_t len;
    unsigned n;
    int w;

    if (base == NULL || base[0] != '/') {
        base = "/tmp";
    }
    len = strlen(base);
    while (len > 1 && base[len - 1] == '/') {
        len--;
    }
    for (n = 0; n < 100; n++) {
        w = snprintf(tmp, sizeof tmp, "%.*s/marcii-output.%ld.%u", (int)len,
                     base, (long)getpid(), n);
        if (w < 0 || (size_t)w >= sizeof tmp) {
            fprintf(stderr, "test_output: $TMPDIR is too long\n");
            return 0;
        }
        if (mkdir(tmp, 0700) == 0) {
            return 1;
        }
        if (errno != EEXIST) {
            break;
        }
    }
    perror(tmp);
    return 0;
}

int main(void)
{
    char path[512];
    int status;

    if (!make_tmp()) {
        return 1;
    }
    utf8_init_locale();
    unit_begin(&u, "output");
    test_downgrade();
    test_plain_rows();
    test_color_rows();
    test_file();
    test_file_errors();
    test_failures();
    test_prompt_rows();
    test_pauses();
    status = unit_end(&u);
    path_in_tmp(path, sizeof path, "out.txt");
    unlink(path);
    rmdir(tmp);
    return status;
}
