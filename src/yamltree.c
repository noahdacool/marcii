/*
 * yamltree: YAML text to a tree of nodes. See yamltree.h.
 */
#include "yamltree.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <yaml.h>

#include "diag.h"

/*
 * The deepest nesting of sequences and mappings read. libyaml 0.2.5's
 * scanner takes time quadratic in the depth (each token checks every open
 * flow level), so stopping here keeps any file quick to reject; marcii's
 * own files nest three or four levels.
 */
#define YAMLTREE_MAX_DEPTH 1000

/*
 * An anchor (&name) read so far. The newest comes first, so a name that is
 * defined again refers to its latest node, as YAML says.
 */
struct anchor {
    const char *name;
    struct yamltree_node *node;
    int open; /* 1 while its sequence or mapping is still being read */
    struct anchor *next;
};

/* A sequence or mapping whose end has not been read yet. */
struct frame {
    struct yamltree_node *node;
    struct anchor *anchor;           /* the node's anchor, or NULL */
    struct yamltree_node **children; /* the items so far; a mapping's keys
                                        and values alternate; malloc'd */
    size_t count;
    size_t cap;
};

struct builder {
    struct arena *a;
    struct frame *frames; /* the open collections, innermost last;
                             malloc'd */
    size_t depth;
    size_t cap;
    struct anchor *anchors;
    struct yamltree_node *root;
    int documents;
    struct yamltree_error *err;
};

/* Fills in the error, at a position counted from 1, and returns 0. */
static int fail(struct builder *b, size_t line, size_t column,
                const char *fmt, ...) DIAG_PRINTF(4, 5);

static int fail(struct builder *b, size_t line, size_t column,
                const char *fmt, ...)
{
    va_list ap;
    va_list probe;
    char *text;
    int n;

    va_start(ap, fmt);
    va_copy(probe, ap);
    n = vsnprintf(NULL, 0, fmt, probe);
    va_end(probe);
    if (n < 0) {
        text = arena_strdup(b->a, "invalid YAML");
    } else {
        text = arena_alloc(b->a, (size_t)n + 1);
        vsnprintf(text, (size_t)n + 1, fmt, ap);
    }
    va_end(ap);
    b->err->line = line;
    b->err->column = column;
    b->err->text = text;
    return 0;
}

/* Grows a malloc'd array of *cap elements of size bytes to hold one more. */
static void *grow(void *array, size_t *cap, size_t size)
{
    size_t n = *cap == 0 ? 8 : *cap * 2;

    if (n < *cap || n > SIZE_MAX / size) {
        diag_out_of_memory();
    }
    array = realloc(array, n * size);
    if (array == NULL) {
        diag_out_of_memory();
    }
    *cap = n;
    return array;
}

static struct yamltree_node *new_node(struct builder *b,
                                      enum yamltree_kind kind,
                                      yaml_mark_t mark)
{
    struct yamltree_node *n = arena_calloc(b->a, 1, sizeof *n);

    /* libyaml counts lines and columns from 0. */
    n->kind = kind;
    n->line = mark.line + 1;
    n->column = mark.column + 1;
    return n;
}

/*
 * Adds node, which an event at mark gave, to the innermost open
 * collection, or makes it the root.
 */
static int add(struct builder *b, struct yamltree_node *node,
               yaml_mark_t mark)
{
    struct frame *f;

    if (b->depth == 0) {
        b->root = node;
        return 1;
    }
    f = &b->frames[b->depth - 1];
    if (f->node->kind == YAMLTREE_MAPPING && f->count % 2 == 0
        && node->kind != YAMLTREE_SCALAR) {
        return fail(b, mark.line + 1, mark.column + 1,
                    "a mapping key must be a scalar, not a %s",
                    node->kind == YAMLTREE_SEQUENCE ? "sequence"
                                                    : "mapping");
    }
    if (f->count == f->cap) {
        f->children = grow(f->children, &f->cap, sizeof *f->children);
    }
    f->children[f->count++] = node;
    return 1;
}

static struct anchor *add_anchor(struct builder *b, const yaml_char_t *name,
                                 struct yamltree_node *node, int open)
{
    struct anchor *anchor = arena_alloc(b->a, sizeof *anchor);

    anchor->name = arena_strdup(b->a, (const char *)name);
    anchor->node = node;
    anchor->open = open;
    anchor->next = b->anchors;
    b->anchors = anchor;
    return anchor;
}

static int scalar(struct builder *b, const yaml_event_t *e)
{
    struct yamltree_node *n = new_node(b, YAMLTREE_SCALAR, e->start_mark);
    size_t len = e->data.scalar.length;
    char *text;

    if (len == SIZE_MAX) {
        diag_out_of_memory();
    }
    text = arena_alloc(b->a, len + 1);
    if (len > 0) {
        memcpy(text, e->data.scalar.value, len);
    }
    text[len] = '\0';
    n->text = text;
    n->length = len;
    /* A tag, even "!", makes the text a string (YAML 1.2, § 6.9.1). */
    n->plain = e->data.scalar.style == YAML_PLAIN_SCALAR_STYLE
               && e->data.scalar.tag == NULL;
    if (e->data.scalar.anchor != NULL) {
        add_anchor(b, e->data.scalar.anchor, n, 0);
    }
    return add(b, n, e->start_mark);
}

static int open_collection(struct builder *b, enum yamltree_kind kind,
                           const yaml_char_t *anchor, yaml_mark_t mark)
{
    struct yamltree_node *n;
    struct frame *f;

    if (b->depth == YAMLTREE_MAX_DEPTH) {
        return fail(b, mark.line + 1, mark.column + 1,
                    "nested more than %d levels deep", YAMLTREE_MAX_DEPTH);
    }
    n = new_node(b, kind, mark);
    if (b->depth == b->cap) {
        b->frames = grow(b->frames, &b->cap, sizeof *b->frames);
    }
    f = &b->frames[b->depth++];
    f->node = n;
    f->anchor = anchor == NULL ? NULL : add_anchor(b, anchor, n, 1);
    f->children = NULL;
    f->count = 0;
    f->cap = 0;
    return 1;
}

static int same_key(const struct yamltree_pair *p,
                    const struct yamltree_pair *q)
{
    return p->key->length == q->key->length
           && memcmp(p->key->text, q->key->text, p->key->length) == 0;
}

/* Orders pairs by key; equal keys stay in the order they were written. */
static int compare_pairs(const void *x, const void *y)
{
    const struct yamltree_pair *p = *(const struct yamltree_pair *const *)x;
    const struct yamltree_pair *q = *(const struct yamltree_pair *const *)y;
    size_t n = p->key->length;
    int c;

    if (n != q->key->length) {
        return n < q->key->length ? -1 : 1;
    }
    c = memcmp(p->key->text, q->key->text, n);
    if (c != 0) {
        return c;
    }
    return p < q ? -1 : p > q;
}

/*
 * The YAML spec requires the keys of a mapping to be unique, and libyaml
 * does not check. Reports the first repeat in the text, by sorting, so a
 * mapping of many keys does not take quadratic time.
 */
static int check_keys(struct builder *b, const struct yamltree_node *map)
{
    const struct yamltree_pair **sorted;
    const struct yamltree_pair *repeat = NULL;
    const struct yamltree_pair *first = NULL;
    size_t i;

    if (map->count < 2) {
        return 1;
    }
    if (map->count > SIZE_MAX / sizeof *sorted) {
        diag_out_of_memory();
    }
    sorted = malloc(map->count * sizeof *sorted);
    if (sorted == NULL) {
        diag_out_of_memory();
    }
    for (i = 0; i < map->count; i++) {
        sorted[i] = &map->pairs[i];
    }
    qsort(sorted, map->count, sizeof *sorted, compare_pairs);
    for (i = 1; i < map->count; i++) {
        /* sorted[i] repeats the key that starts a run at sorted[i - 1]. */
        if (same_key(sorted[i - 1], sorted[i])
            && (i == 1 || !same_key(sorted[i - 2], sorted[i - 1]))
            && (repeat == NULL || sorted[i] < repeat)) {
            repeat = sorted[i];
            first = sorted[i - 1];
        }
    }
    free(sorted);
    if (repeat != NULL) {
        return fail(b, repeat->key->line, repeat->key->column,
                    "duplicate key '%s' (first at line %zu)",
                    yamltree_excerpt(b->a, repeat->key), first->key->line);
    }
    return 1;
}

static int close_collection(struct builder *b)
{
    struct frame *f = &b->frames[--b->depth];
    struct yamltree_node *n = f->node;
    yaml_mark_t mark;
    size_t i;

    if (n->kind == YAMLTREE_SEQUENCE) {
        n->count = f->count;
        n->items = arena_calloc(b->a, f->count, sizeof *n->items);
        for (i = 0; i < f->count; i++) {
            n->items[i] = f->children[i];
        }
    } else {
        /* libyaml gives every key a value, if only an empty scalar. */
        n->count = f->count / 2;
        n->pairs = arena_calloc(b->a, n->count, sizeof *n->pairs);
        for (i = 0; i < n->count; i++) {
            n->pairs[i].key = f->children[2 * i];
            n->pairs[i].value = f->children[2 * i + 1];
        }
    }
    free(f->children);
    f->children = NULL;
    if (f->anchor != NULL) {
        f->anchor->open = 0;
    }
    if (n->kind == YAMLTREE_MAPPING && !check_keys(b, n)) {
        return 0;
    }
    mark.index = 0;
    mark.line = n->line - 1;
    mark.column = n->column - 1;
    return add(b, n, mark);
}

static int alias(struct builder *b, const yaml_event_t *e)
{
    const char *name = (const char *)e->data.alias.anchor;
    struct anchor *anchor;

    for (anchor = b->anchors; anchor != NULL; anchor = anchor->next) {
        if (strcmp(anchor->name, name) == 0) {
            break;
        }
    }
    if (anchor == NULL) {
        return fail(b, e->start_mark.line + 1, e->start_mark.column + 1,
                    "alias *%s names no anchor", name);
    }
    if (anchor->open) {
        /* A node that contains itself has no end. */
        return fail(b, e->start_mark.line + 1, e->start_mark.column + 1,
                    "alias *%s is inside the node it names", name);
    }
    return add(b, anchor->node, e->start_mark);
}

/* Handles one event. Sets *done at the end of the stream. */
static int handle(struct builder *b, const yaml_event_t *e, int *done)
{
    switch (e->type) {
    case YAML_STREAM_END_EVENT:
        *done = 1;
        return 1;
    case YAML_DOCUMENT_START_EVENT:
        if (b->documents++ > 0) {
            return fail(b, e->start_mark.line + 1,
                        e->start_mark.column + 1,
                        "only one document is allowed, and a second "
                        "starts here");
        }
        return 1;
    case YAML_ALIAS_EVENT:
        return alias(b, e);
    case YAML_SCALAR_EVENT:
        return scalar(b, e);
    case YAML_SEQUENCE_START_EVENT:
        return open_collection(b, YAMLTREE_SEQUENCE,
                               e->data.sequence_start.anchor, e->start_mark);
    case YAML_MAPPING_START_EVENT:
        return open_collection(b, YAMLTREE_MAPPING,
                               e->data.mapping_start.anchor, e->start_mark);
    case YAML_SEQUENCE_END_EVENT:
    case YAML_MAPPING_END_EVENT:
        return close_collection(b);
    default:
        return 1;
    }
}

/*
 * The line and column of the byte at offset in text, both counted from 1.
 * libyaml gives only a byte offset for a reader error, such as invalid
 * UTF-8; a byte-order mark takes no column, as in libyaml's own counts.
 */
static void position_of(const char *text, size_t len, size_t offset,
                        size_t *line, size_t *column)
{
    size_t i = 0;

    *line = 1;
    *column = 1;
    if (offset > len) {
        offset = len;
    }
    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        i = 3;
    }
    for (; i < offset; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == '\n' || (c == '\r' && (i + 1 == len || text[i + 1] != '\n'))) {
            (*line)++;
            *column = 1;
        } else if ((c & 0xC0) != 0x80) {
            /* Each character but a line break starts with such a byte. */
            (*column)++;
        }
    }
}

static int parser_failed(struct builder *b, const yaml_parser_t *p,
                         const char *text, size_t len)
{
    const char *problem = p->problem != NULL ? p->problem : "invalid YAML";
    size_t offset = p->problem_offset;
    size_t line;
    size_t column;

    switch (p->error) {
    case YAML_MEMORY_ERROR:
        diag_out_of_memory();
    case YAML_READER_ERROR:
        /*
         * For a UTF-8 character cut short, libyaml gives the offset of the
         * byte that cut it; the position named is the character's start.
         */
        if (strstr(problem, "trailing") != NULL) {
            while (offset > 0 && offset <= len
                   && ((unsigned char)text[offset - 1] & 0xC0) == 0x80) {
                offset--;
            }
            if (offset > 0 && offset <= len
                && ((unsigned char)text[offset - 1] & 0xC0) == 0xC0) {
                offset--;
            }
        }
        position_of(text, len, offset, &line, &column);
        if (p->problem_value == -1) {
            return fail(b, line, column, "%s", problem);
        }
        /* libyaml's value is a byte for an "octet" problem, else a
           character. */
        if (strstr(problem, "octet") != NULL) {
            return fail(b, line, column, "%s (byte 0x%02X)", problem,
                        (unsigned)p->problem_value);
        }
        return fail(b, line, column, "%s (U+%04X)", problem,
                    (unsigned)p->problem_value);
    default:
        return fail(b, p->problem_mark.line + 1, p->problem_mark.column + 1,
                    "%s", problem);
    }
}

int yamltree_parse(struct arena *a, const char *text, size_t len,
                   struct yamltree_node **root, struct yamltree_error *err)
{
    yaml_parser_t parser;
    yaml_event_t event;
    struct builder b;
    int done = 0;
    int ok = 1;
    size_t i;

    memset(&b, 0, sizeof b);
    b.a = a;
    b.err = err;
    *root = NULL;
    err->line = 0;
    err->column = 0;
    err->text = NULL;

    if (!yaml_parser_initialize(&parser)) {
        diag_out_of_memory();
    }
    yaml_parser_set_input_string(&parser, (const unsigned char *)text, len);
    while (ok && !done) {
        if (!yaml_parser_parse(&parser, &event)) {
            ok = parser_failed(&b, &parser, text, len);
            break;
        }
        ok = handle(&b, &event, &done);
        yaml_event_delete(&event);
    }
    yaml_parser_delete(&parser);

    /* After an error, collections may still be open. */
    for (i = 0; i < b.depth; i++) {
        free(b.frames[i].children);
    }
    free(b.frames);
    if (ok) {
        *root = b.root;
    }
    return ok;
}

struct yamltree_node *yamltree_get(const struct yamltree_node *map,
                                   const char *key)
{
    size_t i;

    if (map == NULL || map->kind != YAMLTREE_MAPPING) {
        return NULL;
    }
    for (i = 0; i < map->count; i++) {
        if (yamltree_is(map->pairs[i].key, key)) {
            return map->pairs[i].value;
        }
    }
    return NULL;
}

int yamltree_is(const struct yamltree_node *n, const char *s)
{
    size_t len = strlen(s);

    return n->kind == YAMLTREE_SCALAR && n->length == len
           && memcmp(n->text, s, len) == 0;
}

int yamltree_is_null(const struct yamltree_node *n)
{
    return n->kind == YAMLTREE_SCALAR && n->plain
           && (n->length == 0 || yamltree_is(n, "~")
               || yamltree_is(n, "null") || yamltree_is(n, "Null")
               || yamltree_is(n, "NULL"));
}

/* Excerpts are cut to this many characters, "..." included. */
#define EXCERPT_MAX 40

const char *yamltree_excerpt(struct arena *a, const struct yamltree_node *n)
{
    const unsigned char *s;
    size_t chars = 0;
    size_t keep;
    size_t i;
    char *out;
    char *p;

    if (n->kind == YAMLTREE_SEQUENCE) {
        return "(a list)";
    }
    if (n->kind == YAMLTREE_MAPPING) {
        return "(a mapping)";
    }
    s = (const unsigned char *)n->text;
    for (i = 0; i < n->length; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            chars++;
        }
    }
    keep = chars <= EXCERPT_MAX ? chars : EXCERPT_MAX - 3;
    p = out = arena_alloc(a, n->length + 4);
    for (i = 0; i < n->length; i++) {
        if ((s[i] & 0xC0) != 0x80 && keep-- == 0) {
            break;
        }
        if (s[i] < 0x20 || s[i] == 0x7F) {
            *p++ = '?';
        } else if (s[i] == 0xC2 && i + 1 < n->length && s[i + 1] >= 0x80
                   && s[i + 1] <= 0x9F) {
            /* U+0080 to U+009F, the C1 control characters. */
            *p++ = '?';
            i++;
        } else {
            *p++ = (char)s[i];
        }
    }
    if (chars > EXCERPT_MAX) {
        memcpy(p, "...", 3);
        p += 3;
    }
    *p = '\0';
    return out;
}
