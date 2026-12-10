/*
 * Parser tests for src/markdown.c (SPEC.md § Markdown support,
 * § Directives; OP-16, OP-17, OP-20 to OP-24, OP-27, OP-44, OP-56, OP-62,
 * OP-63).
 *
 * Most cases are in the files named on the command line, the .txt files
 * in tests/parser. A case there looks like this:
 *
 *     %%% OP-20: every newline starts a new line
 *     one
 *     two
 *     %%%
 *     paragraph
 *       | "one"
 *       | "two"
 *     %%%
 *
 * The first line names the case, and the name must cite the spec point it
 * checks. Lines of the form "%%%@ indent_spaces=4" may follow it; the
 * default is 2, the config's. Then come the input, each line ending with a
 * newline, and the blocks the parser should give, in the form dump_block
 * writes. In the input, → is a tab and ␣ a space, as in the CommonMark
 * spec, for whitespace that would otherwise not show. Outside cases, blank
 * lines and lines starting with # are comments.
 *
 * The cases below, in C, are those a text file cannot hold: carriage
 * returns, NUL bytes, invalid UTF-8, a missing final newline.
 *
 * Every input is parsed from a heap copy of exactly its length, so that
 * AddressSanitizer catches a read past its end.
 *
 * To write a new case, `test_markdown --dump [INDENT_SPACES] < input.md`
 * prints the blocks the parser gives for a file, in the same form.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena.h"
#include "markdown.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* ------------------------------------------------------------------ */
/* A growing string on the heap.                                        */

struct str {
    char *s;
    size_t len;
    size_t cap;
};

static void str_addn(struct str *o, const char *s, size_t n)
{
    if (o->len + n + 1 > o->cap) {
        size_t cap = o->cap == 0 ? 256 : o->cap;
        char *p;

        while (cap < o->len + n + 1) {
            cap *= 2;
        }
        p = realloc(o->s, cap);
        if (p == NULL) {
            perror("test_markdown: realloc");
            exit(2);
        }
        o->s = p;
        o->cap = cap;
    }
    memcpy(o->s + o->len, s, n);
    o->len += n;
    o->s[o->len] = '\0';
}

static void str_add(struct str *o, const char *s)
{
    str_addn(o, s, strlen(s));
}

static void str_printf(struct str *o, const char *fmt, ...)
    UNIT_PRINTF(2, 3);

static void str_printf(struct str *o, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof buf) {
        fputs("test_markdown: str_printf: too long\n", stderr);
        exit(2);
    }
    str_addn(o, buf, (size_t)n);
}

/* ------------------------------------------------------------------ */
/* Dumping blocks.                                                       */

/*
 * Writes s[0..n) in double quotes: `"` and `\` escaped, tab, newline and
 * carriage return as \t, \n and \r, other control characters and bytes
 * that are not valid UTF-8 as \xHH, and valid UTF-8 as it is. A string
 * that is not NUL-terminated, or holds a NUL, is marked, which fails the
 * case: markdown.h promises neither happens.
 */
static void quote(struct str *o, const char *s, size_t n)
{
    size_t i = 0;

    str_add(o, "\"");
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        size_t len;

        if (c == '"' || c == '\\') {
            str_printf(o, "\\%c", c);
            i++;
        } else if (c == '\t') {
            str_add(o, "\\t");
            i++;
        } else if (c == '\n') {
            str_add(o, "\\n");
            i++;
        } else if (c == '\r') {
            str_add(o, "\\r");
            i++;
        } else if (c < 0x20 || c == 0x7F) {
            str_printf(o, "\\x%02X", c);
            i++;
        } else if (c < 0x80) {
            str_addn(o, s + i, 1);
            i++;
        } else if (utf8_decode(s + i, n - i, &len) == UTF8_INVALID) {
            size_t k;

            for (k = 0; k < len; k++) {
                str_printf(o, "\\x%02X", (unsigned char)s[i + k]);
            }
            i += len;
        } else {
            str_addn(o, s + i, len);
            i += len;
        }
    }
    str_add(o, "\"");
    if (s[n] != '\0') {
        str_add(o, "<not NUL-terminated>");
    }
    if (memchr(s, '\0', n) != NULL) {
        str_add(o, "<holds a NUL>");
    }
}

static void dump_block(struct str *o, const struct md_block *b)
{
    static const char *const kinds[] = {
        "", "italic", "bold", "bold-italic", "code",
    };
    static const char *const aligns[] = {
        "leading", "trailing", "hcenter", "justify", "default",
    };
    size_t i;

    switch (b->type) {
    case MD_PARAGRAPH:
        str_add(o, "paragraph");
        break;
    case MD_HEADING:
        str_printf(o, "heading %d", b->level);
        break;
    case MD_ITEM:
        if (b->ordered) {
            str_printf(o, "item %lld%c", b->number, b->marker);
        } else {
            str_printf(o, "item %c", b->marker);
        }
        break;
    case MD_CODE_BLOCK:
        str_add(o, "code");
        break;
    case MD_RULE:
        str_add(o, "rule");
        break;
    case MD_DIRECTIVE:
        if (b->directive == MD_PAUSE) {
            str_add(o, "pause");
            if (b->prompt == NULL) {
                str_add(o, " <NULL prompt>");
            } else if (b->prompt_len > 0 || b->prompt[0] != '\0') {
                str_add(o, " ");
                quote(o, b->prompt, b->prompt_len);
            }
        } else {
            str_printf(o, "align %s", aligns[b->align]);
        }
        break;
    }
    if (b->depth != 0) {
        str_printf(o, " depth=%d", b->depth);
    }
    if (b->indent != 0) {
        str_printf(o, " indent=%d", b->indent);
    }
    if (b->blank_before) {
        str_add(o, " blank");
    }
    if (b->continued) {
        str_add(o, " continued");
    }
    str_add(o, "\n");
    for (i = 0; i < b->nlines; i++) {
        const struct md_line *l = &b->lines[i];
        size_t k;

        str_add(o, "  |");
        if (l->indent != 0) {
            str_printf(o, " indent=%d", l->indent);
        }
        for (k = 0; k < l->nruns; k++) {
            const struct md_run *r = &l->runs[k];

            str_printf(o, " %s", kinds[r->kind]);
            quote(o, r->text, r->len);
            if (r->len == 0) {
                str_add(o, "<empty run>");
            }
            if (k > 0 && l->runs[k - 1].kind == r->kind) {
                str_add(o, "<same kind as the run before>");
            }
        }
        str_add(o, "\n");
    }
}

/* Parses text[0..len) and returns the dump of every block, malloc'd. */
static char *parse_dump(const char *text, size_t len, int indent_spaces)
{
    struct arena a;
    struct md_options opts;
    struct md_parser *p;
    const struct md_block *b;
    struct str o = { NULL, 0, 0 };
    char *copy = malloc(len > 0 ? len : 1);

    if (copy == NULL) {
        perror("test_markdown: malloc");
        exit(2);
    }
    memcpy(copy, text, len);
    arena_init(&a);
    opts.indent_spaces = indent_spaces;
    p = md_open(&a, copy, len, &opts);
    str_add(&o, "");
    while ((b = md_next(p)) != NULL) {
        dump_block(&o, b);
    }
    /* The end stays the end. */
    if (md_next(p) != NULL) {
        str_add(&o, "<a block after the end>\n");
    }
    arena_free(&a);
    free(copy);
    return o.s;
}

/* Prints s as indented detail lines, one per line of s. */
static void detail_lines(const char *label, const char *s, size_t n)
{
    size_t i = 0;

    unit_detail("%s:", label);
    while (i < n) {
        size_t e = i;

        while (e < n && s[e] != '\n') {
            e++;
        }
        unit_detail("  %.*s", (int)(e - i), s + i);
        i = e + 1;
    }
}

static void check_case(const char *name, const char *input, size_t len,
                       int indent_spaces, const char *want,
                       const char *where)
{
    char *got = parse_dump(input, len, indent_spaces);

    if (!unit_check(&u, strcmp(got, want) == 0, "%s", name)) {
        if (where != NULL) {
            unit_detail("at %s", where);
        }
        unit_detail_string("input", input);
        detail_lines("got", got, strlen(got));
        detail_lines("want", want, strlen(want));
    }
    free(got);
}

/* ------------------------------------------------------------------ */
/* Case files.                                                           */

static char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    struct str o = { NULL, 0, 0 };
    char buf[4096];
    size_t n;

    if (f == NULL) {
        return NULL;
    }
    str_add(&o, "");
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        str_addn(&o, buf, n);
    }
    fclose(f);
    *len = o.len;
    return o.s;
}

/* A line of a case's input: → becomes a tab and ␣ a space. */
static void add_input_line(struct str *o, const char *s, size_t n)
{
    static const char arrow[] = "\xE2\x86\x92"; /* → U+2192 */
    static const char open_box[] = "\xE2\x90\xA3"; /* ␣ U+2423 */
    size_t i = 0;

    while (i < n) {
        if (n - i >= 3 && memcmp(s + i, arrow, 3) == 0) {
            str_add(o, "\t");
            i += 3;
        } else if (n - i >= 3 && memcmp(s + i, open_box, 3) == 0) {
            str_add(o, " ");
            i += 3;
        } else {
            str_addn(o, s + i, 1);
            i++;
        }
    }
    str_add(o, "\n");
}

static int starts_with(const char *s, size_t n, const char *prefix)
{
    size_t k = strlen(prefix);

    return n >= k && memcmp(s, prefix, k) == 0;
}

static void file_error(const char *path, size_t line, const char *what)
{
    unit_check(&u, 0, "%s:%lu: %s", path, (unsigned long)line, what);
}

/* Runs every case in one file; returns the number of cases. */
static int run_file(const char *path)
{
    enum { OUTSIDE, INPUT, EXPECTED } state = OUTSIDE;
    size_t len;
    char *text = read_file(path, &len);
    struct str name = { NULL, 0, 0 };
    struct str input = { NULL, 0, 0 };
    struct str want = { NULL, 0, 0 };
    char where[512];
    int indent_spaces = 2;
    int cases = 0;
    size_t start_line = 0;
    size_t lineno = 0;
    size_t i = 0;

    if (text == NULL) {
        unit_check(&u, 0, "%s: cannot be read", path);
        return 0;
    }
    while (i < len) {
        const char *s = text + i;
        size_t e = i;
        size_t n;

        while (e < len && text[e] != '\n') {
            e++;
        }
        n = e - i;
        i = e < len ? e + 1 : e;
        lineno++;

        if (state == OUTSIDE) {
            if (n == 0 || s[0] == '#') {
                continue;
            }
            if (!starts_with(s, n, "%%% ") || n == 4) {
                file_error(path, lineno, "expected \"%%% NAME\"");
                break;
            }
            free(name.s);
            name.s = NULL;
            name.len = name.cap = 0;
            str_addn(&name, s + 4, n - 4);
            input.len = want.len = 0;
            str_add(&input, "");
            str_add(&want, "");
            indent_spaces = 2;
            start_line = lineno;
            state = INPUT;
            if (strstr(name.s, "OP-") == NULL) {
                file_error(path, lineno, "the case name cites no spec "
                                         "point (OP-NN)");
            }
        } else if (state == INPUT) {
            if (starts_with(s, n, "%%%@ ") && input.len == 0) {
                if (starts_with(s, n, "%%%@ indent_spaces=")) {
                    indent_spaces = atoi(s + 19);
                } else {
                    file_error(path, lineno, "unknown option");
                }
            } else if (n == 3 && memcmp(s, "%%%", 3) == 0) {
                state = EXPECTED;
            } else {
                add_input_line(&input, s, n);
            }
        } else if (n == 3 && memcmp(s, "%%%", 3) == 0) {
            snprintf(where, sizeof where, "%s:%lu", path,
                     (unsigned long)start_line);
            check_case(name.s, input.s, input.len, indent_spaces, want.s,
                       where);
            cases++;
            state = OUTSIDE;
        } else {
            str_addn(&want, s, n);
            str_add(&want, "\n");
        }
    }
    if (state != OUTSIDE) {
        file_error(path, start_line, "the case does not end");
    }
    free(name.s);
    free(input.s);
    free(want.s);
    free(text);
    return cases;
}

/* ------------------------------------------------------------------ */
/* Cases a text file cannot hold.                                        */

struct byte_case {
    const char *name;
    const char *input;
    size_t len;
    const char *want;
};

#define BYTES(s) s, sizeof s - 1

static const struct byte_case byte_cases[] = {
    { "OP-22: a byte-order mark at the start is skipped",
      BYTES("\xEF\xBB\xBF# Title\n"),
      "heading 1\n  | \"Title\"\n" },
    { "OP-22: a byte-order mark is skipped before an item marker",
      BYTES("\xEF\xBB\xBF- one\n"),
      "item -\n  | \"one\"\n" },
    { "OP-22: a byte-order mark after the start is text",
      BYTES("a\xEF\xBB\xBF" "b\n"),
      "paragraph\n  | \"a\xEF\xBB\xBF" "b\"\n" },
    { "OP-22, OP-72: invalid bytes pass through for the renderer's gaps",
      BYTES("a\xFF" "b\xE2\x82 c\xC0\xAF\n"),
      "paragraph\n  | \"a\\xFFb\\xE2\\x82 c\\xC0\\xAF\"\n" },
    { "OP-22, OP-72: invalid bytes inside emphasis and code",
      BYTES("*\xFE* `\xE2\x82`\n"),
      "paragraph\n  | italic\"\\xFE\" \" \" code\"\\xE2\\x82\"\n" },
    { "OP-44: an invalid byte next to * counts as a symbol, as U+FFFD does",
      BYTES("a*\xFF*b\n"),
      "paragraph\n  | \"a*\\xFF*b\"\n" },
    { "OP-22: NUL becomes U+FFFD, as in CommonMark",
      BYTES("a\0b\n"),
      "paragraph\n  | \"a\xEF\xBF\xBD" "b\"\n" },
    { "OP-22: NUL becomes U+FFFD in code spans and code blocks",
      BYTES("`\0`\n```\n\0x\n```\n"),
      "paragraph\n  | code\"\xEF\xBF\xBD\"\n"
      "code\n  | code\"\xEF\xBF\xBD" "x\"\n" },
    { "OP-24: NUL becomes U+FFFD in a pause prompt",
      BYTES("<!-- @marcii pause a\0b -->\n"),
      "pause \"a\xEF\xBF\xBD" "b\"\n" },
    { "OP-20: CRLF and CR end lines as LF does",
      BYTES("one\r\ntwo\rthree\n"),
      "paragraph\n  | \"one\"\n  | \"two\"\n  | \"three\"\n" },
    { "OP-20: a blank line made of CRs",
      BYTES("one\r\rtwo\r\n\r\nthree"),
      "paragraph\n  | \"one\"\nparagraph blank\n  | \"two\"\n"
      "paragraph blank\n  | \"three\"\n" },
    { "OP-18: CR and CRLF in a code block end its lines",
      BYTES("```\r\na\rb\r\n```\r\n"),
      "code\n  | code\"a\"\n  | code\"b\"\n" },
    { "OP-24: a directive's lines may end with CRLF",
      BYTES("<!--\r\n@marcii pause\r\nGo\r\n-->\r\nnext\r\n"),
      "pause \"Go\"\nparagraph\n  | \"next\"\n" },
    { "OP-20: the last line needs no newline",
      BYTES("# h\npara"),
      "heading 1\n  | \"h\"\nparagraph\n  | \"para\"\n" },
    { "OP-18: an unclosed code block ends with the input",
      BYTES("```\ncode"),
      "code\n  | code\"code\"\n" },
    { "OP-20: no input, no blocks",
      BYTES(""),
      "" },
    { "OP-20: only blank lines, no blocks",
      BYTES("\n \n\t\n"),
      "" },
    { "OP-17: a form feed is not whitespace that sets indentation",
      BYTES("\fx\n"),
      "paragraph\n  | \"\\x0Cx\"\n" },
};

/* --dump: prints the blocks of stdin. */
static int dump_stdin(int indent_spaces)
{
    struct str in = { NULL, 0, 0 };
    char buf[4096];
    size_t n;
    char *got;

    str_add(&in, "");
    while ((n = fread(buf, 1, sizeof buf, stdin)) > 0) {
        str_addn(&in, buf, n);
    }
    got = parse_dump(in.s, in.len, indent_spaces);
    fputs(got, stdout);
    free(got);
    free(in.s);
    return 0;
}

int main(int argc, char **argv)
{
    size_t i;
    int cases = 0;
    int k;

    if (argc >= 2 && strcmp(argv[1], "--dump") == 0) {
        return dump_stdin(argc >= 3 ? atoi(argv[2]) : 2);
    }
    unit_begin(&u, "markdown");
    for (i = 0; i < sizeof byte_cases / sizeof byte_cases[0]; i++) {
        const struct byte_case *c = &byte_cases[i];

        check_case(c->name, c->input, c->len, 2, c->want, NULL);
    }
    for (k = 1; k < argc; k++) {
        cases += run_file(argv[k]);
    }
    unit_check(&u, cases > 0, "the case files hold cases (%d)", cases);
    return unit_end(&u);
}
