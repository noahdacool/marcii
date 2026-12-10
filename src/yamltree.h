/*
 * yamltree: YAML text to a tree of nodes, built over the vendored libyaml
 * (SPEC.md § Implementation, OP-44: "libyaml ..., vendored, with a tree
 * builder of about 200 lines").
 *
 * The config file (config.c) and, from M8, themes (theme.c) are read
 * through this module. It turns the text into a tree of scalars, sequences
 * and mappings, each with its position for messages, and leaves the meaning
 * of keys and values to the caller: a value's type comes from the key it
 * belongs to, not from YAML's tag resolution.
 *
 * Every node lives in the caller's arena. Building never recurses, so
 * deeply nested input cannot overflow the stack, and an alias (*name) is
 * the very node its anchor (&name) marks, so aliases never copy.
 *
 * Besides what libyaml rejects, the text is invalid when it holds more than
 * one document, a mapping repeats a key (the YAML spec requires unique
 * keys; libyaml does not check), a mapping key is not a scalar, an alias
 * names no anchor, or the node that contains it, or collections nest more
 * than 1,000 levels deep.
 *
 *     struct yamltree_node *root;
 *     struct yamltree_error err;
 *
 *     if (!yamltree_parse(&arena, text, len, &root, &err)) {
 *         ... report err.line, err.column and err.text ...
 *     }
 */
#ifndef MARCII_YAMLTREE_H
#define MARCII_YAMLTREE_H

#include <stddef.h>

#include "arena.h"

enum yamltree_kind {
    YAMLTREE_SCALAR,
    YAMLTREE_SEQUENCE,
    YAMLTREE_MAPPING
};

struct yamltree_pair;

struct yamltree_node {
    enum yamltree_kind kind;
    size_t line;   /* where the node starts, counted from 1 */
    size_t column; /* counted from 1, in characters */

    /* YAMLTREE_SCALAR */
    const char *text; /* the value, NUL-terminated */
    size_t length;    /* its length in bytes; "\0" in a double-quoted
                         scalar can put a NUL byte inside */
    int plain;        /* 1 when written plain, without quotes, block
                         indicator or tag: only then can it be null */

    /* YAMLTREE_SEQUENCE: count items; YAMLTREE_MAPPING: count pairs, in
       the order written */
    size_t count;
    struct yamltree_node **items;
    struct yamltree_pair *pairs;
};

struct yamltree_pair {
    struct yamltree_node *key; /* always a scalar */
    struct yamltree_node *value;
};

/* Why a text is not valid YAML. */
struct yamltree_error {
    size_t line;      /* where the problem is, counted from 1 */
    size_t column;    /* counted from 1, in characters */
    const char *text; /* what is wrong, in the arena: one line, such as
                         "did not find expected key" */
};

/*
 * Parses the len bytes at text as one YAML document. Returns 1 and stores
 * its root node in *root, or NULL when the text holds no document at all,
 * as an empty file or one with only comments. Returns 0 when the text is
 * not valid YAML, and fills *err. Running out of memory ends the run
 * through diag_out_of_memory.
 */
int yamltree_parse(struct arena *a, const char *text, size_t len,
                   struct yamltree_node **root, struct yamltree_error *err);

/*
 * The value of key in the mapping map, or NULL when map has no such key or
 * is not a mapping.
 */
struct yamltree_node *yamltree_get(const struct yamltree_node *map,
                                   const char *key);

/*
 * 1 when n is YAML's null: a plain scalar that is empty, ~, null, Null or
 * NULL (the YAML 1.2 core schema).
 */
int yamltree_is_null(const struct yamltree_node *n);

/*
 * 1 when n is a scalar whose whole text is s.
 */
int yamltree_is(const struct yamltree_node *n, const char *s);

/*
 * A scalar's text made safe for a one-line message (OP-73): control
 * characters become '?', and a text over 40 characters is cut to 37 and
 * "...". Returns a string in the arena; for a sequence or a mapping,
 * "(a list)" or "(a mapping)".
 */
const char *yamltree_excerpt(struct arena *a, const struct yamltree_node *n);

#endif
