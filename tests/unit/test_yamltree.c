/*
 * Unit tests for src/yamltree.c: YAML text to a tree of nodes, over the
 * vendored libyaml (SPEC.md § Implementation, OP-44), as the config file
 * (OP-13) and, later, themes use it.
 *
 * Each text is parsed from a heap copy of exactly its length, so that
 * AddressSanitizer catches a read past its end, and the arena is freed after
 * every case, so that LeakSanitizer catches anything left behind, on error
 * paths too.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena.h"
#include "yamltree.h"
#include "unit.h"

static struct unit u;

/* A growing string, for dumps. */
struct buf {
    char *s;
    size_t len;
    size_t cap;
};

static void put(struct buf *b, const char *fmt, ...) UNIT_PRINTF(2, 3);

static void put(struct buf *b, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        abort();
    }
    while (b->len + (size_t)n + 1 > b->cap) {
        b->cap = b->cap == 0 ? 256 : b->cap * 2;
        b->s = realloc(b->s, b->cap);
        if (b->s == NULL) {
            abort();
        }
    }
    va_start(ap, fmt);
    vsnprintf(b->s + b->len, (size_t)n + 1, fmt, ap);
    va_end(ap);
    b->len += (size_t)n;
}

/*
 * Writes n compactly: a plain scalar as its text, any other scalar in
 * double quotes, [a, b] and {k: v}. With pos, each node is followed by
 * @line:column.
 */
static void dump(struct buf *b, const struct yamltree_node *n, int pos)
{
    size_t i;

    switch (n->kind) {
    case YAMLTREE_SCALAR:
        if (n->plain) {
            put(b, "%s", n->text);
        } else {
            put(b, "\"");
            for (i = 0; i < n->length; i++) {
                unsigned char c = (unsigned char)n->text[i];

                if (c < 0x20 || c == '"' || c == '\\') {
                    put(b, "\\x%02X", c);
                } else {
                    put(b, "%c", c);
                }
            }
            put(b, "\"");
        }
        break;
    case YAMLTREE_SEQUENCE:
        put(b, "[");
        for (i = 0; i < n->count; i++) {
            put(b, i > 0 ? ", " : "");
            dump(b, n->items[i], pos);
        }
        put(b, "]");
        break;
    case YAMLTREE_MAPPING:
        put(b, "{");
        for (i = 0; i < n->count; i++) {
            put(b, i > 0 ? ", " : "");
            dump(b, n->pairs[i].key, pos);
            put(b, ": ");
            dump(b, n->pairs[i].value, pos);
        }
        put(b, "}");
        break;
    }
    if (pos) {
        put(b, "@%zu:%zu", n->line, n->column);
    }
}

/* What one parse gave. */
struct result {
    struct arena arena;
    char *copy;
    struct yamltree_node *root;
    struct yamltree_error err;
    int ok;
};

static void parse(struct result *r, const char *text, size_t len)
{
    r->copy = malloc(len > 0 ? len : 1);
    if (r->copy == NULL) {
        abort();
    }
    if (len > 0) {
        memcpy(r->copy, text, len);
    }
    arena_init(&r->arena);
    r->ok = yamltree_parse(&r->arena, r->copy, len, &r->root, &r->err);
}

static void done(struct result *r)
{
    arena_free(&r->arena);
    free(r->copy);
}

/* Checks that text parses, and that its tree dumps as want. */
static void expect_tree(const char *name, const char *text, size_t len,
                        int pos, const char *want)
{
    struct result r;
    struct buf b = { NULL, 0, 0 };

    parse(&r, text, len);
    if (r.ok && r.root != NULL) {
        dump(&b, r.root, pos);
    } else if (r.ok) {
        put(&b, "(no document)");
    } else {
        put(&b, "(error %zu:%zu: %s)", r.err.line, r.err.column, r.err.text);
    }
    unit_check_string(&u, b.s, want, name);
    free(b.s);
    done(&r);
}

#define TREE(name, s, want) expect_tree(name, s, sizeof s - 1, 0, want)
#define TREE_AT(name, s, want) expect_tree(name, s, sizeof s - 1, 1, want)

/* Checks that text is invalid, with the error at line:column saying want. */
static void expect_error(const char *name, const char *text, size_t len,
                         size_t line, size_t column, const char *want)
{
    struct result r;
    int ok;

    parse(&r, text, len);
    ok = !r.ok && r.root == NULL && r.err.line == line
         && r.err.column == column && r.err.text != NULL
         && strcmp(r.err.text, want) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        if (r.ok) {
            unit_detail("parsed without an error");
        } else {
            unit_detail("error at %zu:%zu, want %zu:%zu", r.err.line,
                        r.err.column, line, column);
            unit_detail_string("text", r.err.text);
            unit_detail_string("want", want);
        }
    }
    done(&r);
}

#define ERROR(name, s, line, column, want) \
    expect_error(name, s, sizeof s - 1, line, column, want)

static void test_trees(void)
{
    TREE("OP-44: block and flow collections become a tree, in the order "
         "written",
         "font_paths:\n"
         "  - ~/fonts\n"
         "  - 'my fonts'\n"
         "width: { terminal: auto, other: 128 }\n"
         "list_marker: [\"*\", -->]\n"
         "spacing:\n"
         "  line: 1\n"
         "  paragraph: -3\n",
         "{font_paths: [~/fonts, \"my fonts\"], "
         "width: {terminal: auto, other: 128}, "
         "list_marker: [\"*\", -->], "
         "spacing: {line: 1, paragraph: -3}}");
    TREE_AT("positions count lines and columns from 1, in characters",
            "a:\n"
            "  - x\n"
            "  - [y, {z: 1}]\n"
            "\xC3\xA9\xC3\xA9: v\n",
            "{a@1:1: [x@2:5, [y@3:6, {z@3:10: 1@3:13}@3:9]@3:5]@2:3, "
            "\xC3\xA9\xC3\xA9@4:1: v@4:5}@1:1");
    TREE("OP-13: an empty text holds no document", "", "(no document)");
    TREE("OP-13: a text of only comments and blank lines holds no document",
         "# marcii\n\n   # nothing here\n", "(no document)");
    TREE("a document marker alone gives an empty plain scalar, null",
         "---\n", "");
    TREE("an explicit document end is allowed", "a: 1\n...\n", "{a: 1}");
    TREE("a top-level scalar or sequence is a tree like any other",
         "- a\n- b\n", "[a, b]");
    TREE("quoted scalars keep their escapes and are not plain",
         "- \"tab\\there\"\n- 'it''s'\n- \"\\u00e9\"\n- \"\"\n",
         "[\"tab\\x09here\", \"it's\", \"\xC3\xA9\", \"\"]");
    TREE("block scalars keep their lines and are not plain",
         "a: |\n  one\n  two\n"
         "b: >\n  three\n  four\n",
         "{a: \"one\\x0Atwo\\x0A\", b: \"three four\\x0A\"}");
    TREE("a tag makes a scalar a string, not plain",
         "a: !!str null\nb: ! 12\n", "{a: \"null\", b: \"12\"}");
    TREE("an empty value is an empty plain scalar", "a:\nb: ~\n",
         "{a: , b: ~}");
    TREE("OP-22: a byte-order mark is skipped",
         "\xEF\xBB\xBF" "a: 1\n", "{a: 1}");
    TREE_AT("CR LF line ends count as one line break",
            "a: 1\r\nb: 2\r\n", "{a@1:1: 1@1:4, b@2:1: 2@2:4}@1:1");
    TREE("a UTF-16 text with a byte-order mark is read as UTF-8 text",
         "\xFF\xFE" "a\0:\0 \0\xE9\0\n\0", "{a: \xC3\xA9}");
    TREE("a merge key << is an ordinary key",
         "b: &b {a: 1}\nx:\n  <<: *b\n  c: 2\n",
         "{b: {a: 1}, x: {<<: {a: 1}, c: 2}}");
}

static void test_scalars(void)
{
    struct result r;
    static const char text[] = "- \"a\\0b\"\n";

    parse(&r, text, sizeof text - 1);
    unit_check(&u, r.ok && r.root->items[0]->length == 3
               && memcmp(r.root->items[0]->text, "a\0b", 4) == 0,
               "\\0 in a double-quoted scalar is kept, and the length "
               "counts it");
    done(&r);
}

static void test_nulls(void)
{
    static const char text[] =
        "-\n- ~\n- null\n- Null\n- NULL\n- \"\"\n- '~'\n- \"null\"\n"
        "- !!str null\n- nul\n- NuLL\n- None\n";
    static const int want[] = { 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
    struct result r;
    size_t i;
    int ok;

    parse(&r, text, sizeof text - 1);
    ok = r.ok && r.root->count == sizeof want / sizeof want[0];
    for (i = 0; ok && i < r.root->count; i++) {
        if (yamltree_is_null(r.root->items[i]) != want[i]) {
            unit_detail("item %zu: got %d", i,
                        yamltree_is_null(r.root->items[i]));
            ok = 0;
        }
    }
    unit_check(&u, ok, "null is a plain scalar that is empty, ~, null, Null "
               "or NULL, as in YAML 1.2's core schema");
    done(&r);
}

static void test_aliases(void)
{
    struct result r;
    static const char shared[] = "a: &x [1, {b: 2}]\nc: *x\n";
    static const char redefined[] = "a: &x 1\nb: *x\nc: &x 2\nd: *x\n";
    static const char key[] = "a: &k name\n*k : 2\n";

    parse(&r, shared, sizeof shared - 1);
    unit_check(&u, r.ok && yamltree_get(r.root, "a") != NULL
               && yamltree_get(r.root, "a") == yamltree_get(r.root, "c"),
               "an alias is the node its anchor marks, not a copy");
    done(&r);

    parse(&r, redefined, sizeof redefined - 1);
    unit_check(&u, r.ok && yamltree_is(yamltree_get(r.root, "b"), "1")
               && yamltree_is(yamltree_get(r.root, "d"), "2"),
               "an anchor defined again: later aliases name the new node");
    done(&r);

    parse(&r, key, sizeof key - 1);
    unit_check(&u, r.ok && yamltree_is(yamltree_get(r.root, "name"), "2"),
               "an alias of a scalar can be a mapping key");
    done(&r);
}

static void test_get(void)
{
    struct result r;
    static const char text[] = "a: 1\nab: 2\nlist: [a]\n";

    parse(&r, text, sizeof text - 1);
    unit_check(&u, r.ok && yamltree_is(yamltree_get(r.root, "ab"), "2")
               && yamltree_get(r.root, "b") == NULL
               && yamltree_get(r.root, "") == NULL
               && yamltree_get(yamltree_get(r.root, "list"), "a") == NULL
               && yamltree_get(NULL, "a") == NULL,
               "yamltree_get finds a key, and gives NULL for a missing key "
               "or a node that is not a mapping");
    unit_check(&u, r.ok && yamltree_is(r.root->pairs[0].key, "a")
               && !yamltree_is(r.root->pairs[0].key, "ab")
               && !yamltree_is(r.root->pairs[0].key, "")
               && !yamltree_is(r.root->pairs[2].value, "[a]"),
               "yamltree_is compares a scalar's whole text");
    done(&r);
}

static void test_errors(void)
{
    ERROR("libyaml's syntax errors give a line and a column, counted from 1",
          "a: [1, 2\n", 2, 1, "did not find expected ',' or ']'");
    ERROR("a key indented under a scalar is an error",
          "a: 1\n b: 2\n", 2, 3,
          "mapping values are not allowed in this context");
    ERROR("a tab used for indentation is an error",
          "a:\n\tb: 1\n", 2, 1, "found character that cannot start any token");
    ERROR("a quoted scalar left open is an error",
          "a: \"abc\n", 2, 1, "found unexpected end of stream");
    ERROR("OP-22: an invalid UTF-8 byte is an error at its character",
          "a: b\xFF\n", 1, 5, "invalid leading UTF-8 octet (byte 0xFF)");
    ERROR("OP-22: after a byte-order mark, columns still count from the "
          "text", "\xEF\xBB\xBF" "a: \xFF\n", 1, 4,
          "invalid leading UTF-8 octet (byte 0xFF)");
    ERROR("OP-22: a UTF-8 character cut short is an error at its start",
          "a: b\xC3\n", 1, 5, "invalid trailing UTF-8 octet (byte 0x0A)");
    ERROR("OP-22: a UTF-8 character cut short by the end is an error at its "
          "start", "a: b\xE2\x82", 1, 5, "incomplete UTF-8 octet sequence");
    ERROR("OP-22: an encoded surrogate is an error",
          "a: \xED\xA0\x80\n", 1, 4, "invalid Unicode character (U+D800)");
    ERROR("a NUL byte is an error",
          "a: b\0c\n", 1, 5, "control characters are not allowed (U+0000)");
    ERROR("a control character is an error",
          "a: \x1B[31m\n", 1, 4,
          "control characters are not allowed (U+001B)");
    ERROR("a second document is an error",
          "a: 1\n---\nb: 2\n", 2, 1,
          "only one document is allowed, and a second starts here");
    ERROR("a repeated key is an error at the repeat (YAML 1.2, § 3.2.1.1)",
          "a: 1\nb: 2\na: 3\n", 3, 1, "duplicate key 'a' (first at line 1)");
    ERROR("a repeated key in a nested flow mapping is an error",
          "x:\n  y: {a: 1, b: 2, a: 3}\n", 2, 19,
          "duplicate key 'a' (first at line 2)");
    ERROR("keys are compared by their text, however they are quoted",
          "color: auto\n\"color\": never\n", 2, 1,
          "duplicate key 'color' (first at line 1)");
    ERROR("of several repeated keys, the first repeat in the text is named",
          "b: 1\na: 1\nc: 1\na: 2\nb: 2\n", 4, 1,
          "duplicate key 'a' (first at line 2)");
    ERROR("a sequence as a mapping key is an error",
          "? [a]\n: 1\n", 1, 3, "a mapping key must be a scalar, not a "
          "sequence");
    ERROR("a mapping as a mapping key is an error",
          "? {a: 1}\n: 1\n", 1, 3, "a mapping key must be a scalar, not a "
          "mapping");
    ERROR("an alias of a mapping used as a key is an error at the alias",
          "x: &m {a: 1}\n*m : 2\n", 2, 1,
          "a mapping key must be a scalar, not a mapping");
    ERROR("an alias that names no anchor is an error",
          "a: *nope\n", 1, 4, "alias *nope names no anchor");
    ERROR("an alias inside the node it names is an error",
          "a: &x [1, *x]\n", 1, 11, "alias *x is inside the node it names");
    ERROR("an anchor used before it is defined is an error",
          "a: *x\nb: &x 1\n", 1, 4, "alias *x names no anchor");
}

/* The deepest nesting yamltree reads. */
#define DEEP 1000

/* Builds DEEP + extra nested flow sequences, closed when close is set. */
static char *nested(size_t extra, int close, size_t *len)
{
    size_t n = DEEP + extra;
    char *text = malloc(2 * n);

    if (text == NULL) {
        abort();
    }
    memset(text, '[', n);
    memset(text + n, ']', n);
    *len = close ? 2 * n : n;
    return text;
}

static void test_deep(void)
{
    struct result r;
    const struct yamltree_node *n;
    size_t depth = 0;
    size_t len;
    char *text = nested(0, 1, &len);

    parse(&r, text, len);
    for (n = r.root; r.ok && n != NULL && n->kind == YAMLTREE_SEQUENCE;
         n = n->count > 0 ? n->items[0] : NULL) {
        depth++;
    }
    unit_check_long(&u, (long)depth, DEEP,
                    "1,000 nested sequences are read, without recursion");
    done(&r);
    free(text);

    /*
     * libyaml's scanner is quadratic in the depth: reading on to 100,000
     * levels would take minutes under the sanitizers.
     */
    text = nested(99000, 1, &len);
    parse(&r, text, len);
    unit_check(&u, !r.ok && r.err.line == 1 && r.err.column == DEEP + 1
               && strcmp(r.err.text,
                         "nested more than 1000 levels deep") == 0,
               "nesting past 1,000 levels is an error, found without "
               "reading on");
    done(&r);
    free(text);

    text = nested(0, 0, &len);
    parse(&r, text, len);
    unit_check(&u, !r.ok, "1,000 sequences left open are an error, and "
               "every open one is freed");
    done(&r);
    free(text);
}

/* Keys in one mapping: a quadratic check would take minutes. */
#define MANY 200000

static void test_many_keys(void)
{
    struct result r;
    size_t cap = (size_t)MANY * 16 + 64;
    char *text = malloc(cap);
    size_t len = 0;
    int i;

    if (text == NULL) {
        abort();
    }
    for (i = 0; i < MANY; i++) {
        len += (size_t)sprintf(text + len, "k%d: %d\n", i, i);
    }
    parse(&r, text, len);
    unit_check(&u, r.ok && r.root->count == MANY
               && yamltree_is(yamltree_get(r.root, "k123456"), "123456"),
               "a mapping of 200,000 keys is checked for repeats in "
               "n log n time");
    done(&r);

    len += (size_t)sprintf(text + len, "k%d: again\n", MANY / 2);
    parse(&r, text, len);
    unit_check(&u, !r.ok && r.err.line == MANY + 1
               && strcmp(r.err.text, "duplicate key 'k100000' (first at "
                         "line 100001)") == 0,
               "a repeat among 200,000 keys is found");
    done(&r);
    free(text);
}

static void expect_excerpt(const char *name, const char *text,
                           const char *want)
{
    struct arena a;
    struct yamltree_node n;

    memset(&n, 0, sizeof n);
    n.kind = YAMLTREE_SCALAR;
    n.text = text;
    n.length = strlen(text);
    arena_init(&a);
    unit_check_string(&u, yamltree_excerpt(&a, &n), want, name);
    arena_free(&a);
}

static void test_excerpts(void)
{
    struct arena a;
    struct yamltree_node n;

    expect_excerpt("OP-73: an excerpt keeps a short text as it is",
                   "font_paths", "font_paths");
    expect_excerpt("OP-73: control characters in an excerpt become ?, so a "
                   "message stays one line", "a\nb\tc\x7F" "d\xC2\x85" "e",
                   "a?b?c?d?e");
    expect_excerpt("OP-73: an excerpt of 40 characters is kept whole",
                   "0123456789012345678901234567890123456789",
                   "0123456789012345678901234567890123456789");
    expect_excerpt("OP-73: a longer text is cut to 37 characters and ...",
                   "01234567890123456789012345678901234567890",
                   "0123456789012345678901234567890123456...");
    expect_excerpt("OP-73: an excerpt is cut between characters, not bytes",
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9",
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
                   "\xC3\xA9\xC3\xA9...");

    memset(&n, 0, sizeof n);
    arena_init(&a);
    n.kind = YAMLTREE_SEQUENCE;
    unit_check_string(&u, yamltree_excerpt(&a, &n), "(a list)",
                      "an excerpt of a sequence says it is a list");
    n.kind = YAMLTREE_MAPPING;
    unit_check_string(&u, yamltree_excerpt(&a, &n), "(a mapping)",
                      "an excerpt of a mapping says it is one");
    arena_free(&a);
}

int main(void)
{
    unit_begin(&u, "yamltree");
    test_trees();
    test_scalars();
    test_nulls();
    test_aliases();
    test_get();
    test_errors();
    test_deep();
    test_many_keys();
    test_excerpts();
    return unit_end(&u);
}
