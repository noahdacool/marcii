/*
 * theme: finding, reading and choosing themes. See theme.h.
 */
#include "theme.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "diag.h"
#include "fontdb.h"
#include "yamltree.h"

/* How far theme_index_load has got with an entry's file. */
enum {
    UNREAD = 0, /* not asked for yet */
    LOADED,     /* read; the theme is ready */
    FAILED      /* could not be used, after a warning (OP-12, OP-130) */
};

/* The extension of a theme file (OP-07). */
#define EXTENSION ".yaml"
#define EXTENSION_LENGTH 5

/* What a warning about a mistake in a valid theme says (OP-130). */
#define IGNORED "ignored"

/* ------------------------------------------------------------------ */
/* Key names (OP-08, OP-52, OP-58).                                     */

static const char *const block_names[THEME_BLOCK_COUNT] = {
    "default", "h1", "h2", "h3", "h4", "h5", "h6", "paragraph", "list",
    "code_block"
};

static const char *const inline_names[THEME_INLINE_COUNT] = {
    "", "italic", "bold", "bold_italic", "code"
};

/*
 * Every style key's name, as theme_key_name gives it (OP-58). The inline
 * kinds of THEME_DEFAULT are no keys: an inline kind written alone is the
 * paragraph's (OP-138), so those slots are never defined.
 */
static const char *const key_names[THEME_BLOCK_COUNT][THEME_INLINE_COUNT] = {
    { "default", "italic", "bold", "bold_italic", "code" },
    { "h1", "h1.italic", "h1.bold", "h1.bold_italic", "h1.code" },
    { "h2", "h2.italic", "h2.bold", "h2.bold_italic", "h2.code" },
    { "h3", "h3.italic", "h3.bold", "h3.bold_italic", "h3.code" },
    { "h4", "h4.italic", "h4.bold", "h4.bold_italic", "h4.code" },
    { "h5", "h5.italic", "h5.bold", "h5.bold_italic", "h5.code" },
    { "h6", "h6.italic", "h6.bold", "h6.bold_italic", "h6.code" },
    { "paragraph", "paragraph.italic", "paragraph.bold",
      "paragraph.bold_italic", "paragraph.code" },
    { "list", "list.italic", "list.bold", "list.bold_italic", "list.code" },
    { "code_block", "code_block.italic", "code_block.bold",
      "code_block.bold_italic", "code_block.code" }
};

const char *theme_key_name(enum theme_block b, enum theme_inline i)
{
    return key_names[b][i];
}

/* What a top-level key of a theme stands for. */
enum key_kind {
    K_UNKNOWN,
    K_DESCRIPTION, /* description (OP-39) */
    K_DEFAULT,     /* default: the theme's default font list */
    K_MARKERS,     /* list_marker (OP-58) */
    K_RULE,        /* hr (OP-19) */
    K_SPACING,     /* spacing (OP-20, OP-26) */
    K_STYLE        /* a style key, such as h1 or h1.bold */
};

struct key {
    enum key_kind kind;
    enum theme_block block; /* K_STYLE */
    enum theme_inline inl;  /* K_STYLE */
};

/* Keys that are not styles, and the slots duplicates are found in. */
#define SLOT_STYLES 5
#define SLOT_COUNT (SLOT_STYLES + THEME_BLOCK_COUNT * THEME_INLINE_COUNT)

static int slot_of(const struct key *k)
{
    if (k->kind == K_STYLE) {
        return SLOT_STYLES + (int)k->block * THEME_INLINE_COUNT + (int)k->inl;
    }
    return (int)k->kind - (int)K_DESCRIPTION;
}

/* The index of the n bytes at s in names[from .. count), or -1. */
static int name_index(const char *s, size_t n, const char *const *names,
                      int from, int count)
{
    int i;

    for (i = from; i < count; i++) {
        if (strlen(names[i]) == n && memcmp(s, names[i], n) == 0) {
            return i;
        }
    }
    return -1;
}

/*
 * What the top-level key text stands for (OP-08, OP-09, OP-58, OP-131).
 *
 * OP-09: every top-level key carries an implied default. prefix, so one
 * written prefix is dropped: default.h1 is h1, and default.bold is bold.
 * A style key is then a block (h1 to h6, paragraph, list, code_block), a
 * block and an inline kind, as h1.bold (OP-58), or an inline kind alone
 * (italic, bold, bold_italic, code), which is the paragraph's: bold is
 * paragraph.bold (OP-138). code_block takes no inline kind: a code block's
 * lines are code, with no emphasis in them (OP-131).
 */
static struct key parse_key(const char *text)
{
    struct key k;
    const char *s = text;
    const char *dot;
    int b;
    int i;

    k.kind = K_UNKNOWN;
    k.block = THEME_DEFAULT;
    k.inl = THEME_PLAIN;
    if (strncmp(s, "default.", 8) == 0) {
        s += 8;
    }
    if (strcmp(s, "description") == 0) {
        k.kind = K_DESCRIPTION;
    } else if (strcmp(s, "default") == 0) {
        k.kind = K_DEFAULT;
    } else if (strcmp(s, "list_marker") == 0) {
        k.kind = K_MARKERS;
    } else if (strcmp(s, "hr") == 0) {
        k.kind = K_RULE;
    } else if (strcmp(s, "spacing") == 0) {
        k.kind = K_SPACING;
    } else if ((dot = strchr(s, '.')) == NULL) {
        b = name_index(s, strlen(s), block_names, THEME_H1,
                       THEME_BLOCK_COUNT);
        i = name_index(s, strlen(s), inline_names, THEME_ITALIC,
                       THEME_INLINE_COUNT);
        if (b >= 0) {
            k.kind = K_STYLE;
            k.block = (enum theme_block)b;
        } else if (i >= 0) {
            /* OP-138: an inline kind alone is the paragraph's. */
            k.kind = K_STYLE;
            k.block = THEME_PARAGRAPH;
            k.inl = (enum theme_inline)i;
        }
    } else {
        b = name_index(s, (size_t)(dot - s), block_names, THEME_H1,
                       THEME_CODE_BLOCK);
        i = name_index(dot + 1, strlen(dot + 1), inline_names, THEME_ITALIC,
                       THEME_INLINE_COUNT);
        if (b >= 0 && i >= 0) {
            k.kind = K_STYLE;
            k.block = (enum theme_block)b;
            k.inl = (enum theme_inline)i;
        }
    }
    return k;
}

/* ------------------------------------------------------------------ */
/* Reading values (OP-130, OP-131).                                     */

/* The theme being read, for messages. */
struct reader {
    struct theme *t;
    const char *origin;
};

/*
 * Warns about the node n of the theme: "<file>:<line>:<column>: <text>",
 * the form config.c uses.
 */
static void warn_at(const struct reader *r, const struct yamltree_node *n,
                    const char *fmt, ...) DIAG_PRINTF(3, 4);

static void warn_at(const struct reader *r, const struct yamltree_node *n,
                    const char *fmt, ...)
{
    va_list ap;
    va_list probe;
    char *text;
    int len;

    va_start(ap, fmt);
    va_copy(probe, ap);
    len = vsnprintf(NULL, 0, fmt, probe);
    va_end(probe);
    if (len < 0) {
        va_end(ap);
        diag_warn("%s:%zu:%zu: %s", r->origin, n->line, n->column, fmt);
        return;
    }
    text = arena_alloc(&r->t->arena, (size_t)len + 1);
    vsnprintf(text, (size_t)len + 1, fmt, ap);
    va_end(ap);
    diag_warn("%s:%zu:%zu: %s", r->origin, n->line, n->column, text);
}

/* 1 when n is a string: a scalar that is not null and holds no NUL byte. */
static int is_string(const struct yamltree_node *n)
{
    return n->kind == YAMLTREE_SCALAR && !yamltree_is_null(n)
           && strlen(n->text) == n->length;
}

/* "<parent>.<child>", for messages, in the theme's arena. */
static const char *dotted(struct reader *r, const char *parent,
                          const char *child)
{
    char *s = arena_alloc(&r->t->arena, strlen(parent) + strlen(child) + 2);

    sprintf(s, "%s.%s", parent, child);
    return s;
}

/*
 * A list of strings, empty ones included (OP-56, OP-19). Returns 0 unless v
 * is a sequence of strings, with at least min of them.
 */
static int read_strings(struct reader *r, const struct yamltree_node *v,
                        size_t min, struct config_list *out)
{
    const char **items;
    size_t i;

    if (v->kind != YAMLTREE_SEQUENCE || v->count < min) {
        return 0;
    }
    items = arena_calloc(&r->t->arena, v->count, sizeof *items);
    for (i = 0; i < v->count; i++) {
        if (!is_string(v->items[i])) {
            return 0;
        }
        items[i] = v->items[i]->text;
    }
    out->items = items;
    out->count = v->count;
    return 1;
}

/*
 * A font list (OP-46, OP-131): each entry a font name, or a mapping with a
 * name and an optional layout, as the config's default_font is read
 * (OP-80); [] is allowed. One bad entry makes the whole list invalid: it
 * warns and returns 0.
 */
static int read_fonts(struct reader *r, const char *name,
                      const struct yamltree_node *v,
                      struct config_font_list *out)
{
    struct config_font *items;
    size_t i;
    size_t j;

    if (v->kind != YAMLTREE_SEQUENCE) {
        warn_at(r, v, "'%s' must be a list of fonts, such as [Big, "
                "Standard]; " IGNORED, name);
        return 0;
    }
    items = arena_calloc(&r->t->arena, v->count, sizeof *items);
    for (i = 0; i < v->count; i++) {
        const struct yamltree_node *e = v->items[i];
        const struct yamltree_node *font = e;
        const struct yamltree_node *layout = NULL;

        items[i].layout = CONFIG_LAYOUT_UNSET;
        if (e->kind == YAMLTREE_MAPPING) {
            font = NULL;
            for (j = 0; j < e->count; j++) {
                const struct yamltree_pair *p = &e->pairs[j];

                if (yamltree_is(p->key, "name")) {
                    font = p->value;
                } else if (yamltree_is(p->key, "layout")) {
                    layout = p->value;
                } else {
                    warn_at(r, p->key, "'%s': a font entry has the keys name "
                            "and layout, not '%s'; " IGNORED, name,
                            yamltree_excerpt(&r->t->arena, p->key));
                    return 0;
                }
            }
        }
        if (font == NULL || !is_string(font) || font->length == 0) {
            warn_at(r, font != NULL ? font : e,
                    "'%s' entries must be a font name, or "
                    "{ name: <font>, layout: <layout> }; " IGNORED, name);
            return 0;
        }
        items[i].name = font->text;
        if (layout != NULL
            && (!is_string(layout)
                || !config_parse_layout(layout->text, &items[i].layout))) {
            warn_at(r, layout,
                    "'%s': '%s' is not a layout: use full, kern, smush or "
                    "default; " IGNORED,
                    name, yamltree_excerpt(&r->t->arena, layout));
            return 0;
        }
    }
    out->items = items;
    out->count = v->count;
    return 1;
}

/* OP-131: the 16 named colors, in ANSI order, then their bright forms. */
static const char *const color_names[16] = {
    "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white",
    "bright_black", "bright_red", "bright_green", "bright_yellow",
    "bright_blue", "bright_magenta", "bright_cyan", "bright_white"
};

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/*
 * A color (OP-10, OP-131): one of the 16 names, in lower case; a 256-color
 * index, a whole number from 0 to 255; or 24-bit #RRGGBB, in hex digits of
 * either case. Returns 1 and fills *out, or 0.
 */
static int parse_color(const struct yamltree_node *v, struct theme_color *out)
{
    const char *s;
    uint32_t rgb = 0;
    int n;
    int i;

    if (!is_string(v)) {
        return 0;
    }
    s = v->text;
    for (i = 0; i < 16; i++) {
        if (strcmp(s, color_names[i]) == 0) {
            out->kind = THEME_COLOR_NAMED;
            out->value = (uint32_t)i;
            return 1;
        }
    }
    if (s[0] == '#' && v->length == 7) {
        for (i = 1; i < 7; i++) {
            int d = hex_digit(s[i]);

            if (d < 0) {
                return 0;
            }
            rgb = rgb * 16 + (uint32_t)d;
        }
        out->kind = THEME_COLOR_RGB;
        out->value = rgb;
        return 1;
    }
    if (config_parse_number(s, 0, &n) && n <= 255) {
        out->kind = THEME_COLOR_INDEX;
        out->value = (uint32_t)n;
        return 1;
    }
    return 0;
}

/* OP-10's attributes, in the order of the THEME_ATTR_* bits. */
static const char *const attribute_names[] = {
    "bold", "dim", "italic", "underline", "reverse", NULL
};

/* A list of attributes (OP-10, OP-131), [] included. Returns 0 if not. */
static int parse_attributes(const struct yamltree_node *v, unsigned *out)
{
    unsigned bits = 0;
    size_t i;
    int k;

    if (v->kind != YAMLTREE_SEQUENCE) {
        return 0;
    }
    for (i = 0; i < v->count; i++) {
        const struct yamltree_node *a = v->items[i];

        if (!is_string(a)) {
            return 0;
        }
        for (k = 0; attribute_names[k] != NULL; k++) {
            if (strcmp(a->text, attribute_names[k]) == 0) {
                break;
            }
        }
        if (attribute_names[k] == NULL) {
            return 0;
        }
        bits |= 1u << k;
    }
    *out = bits;
    return 1;
}

/* A whole number, min or more (OP-131). Returns 0 if not. */
static int parse_number(const struct yamltree_node *v, int min, int *out)
{
    return is_string(v) && config_parse_number(v->text, min, out);
}

/* The fields a style mapping may have, as bits (OP-131). */
enum {
    F_FONTS = 1,
    F_COLOR = 2,
    F_BACKGROUND = 4,
    F_ATTRIBUTES = 8,
    F_PAD_ABOVE = 16,
    F_PAD_BELOW = 32,
    F_MARKER = 64,  /* list_marker entries */
    F_PATTERN = 128, /* hr */
    F_LENGTH = 256,
    F_REPEAT = 512
};

/* Every style, list_marker entries included. */
#define STYLE_FIELDS (F_FONTS | F_COLOR | F_BACKGROUND | F_ATTRIBUTES \
                      | F_PAD_ABOVE | F_PAD_BELOW)
/* hr: no fonts, since a rule is printed as characters (OP-19). */
#define RULE_FIELDS (F_COLOR | F_BACKGROUND | F_ATTRIBUTES | F_PAD_ABOVE \
                     | F_PAD_BELOW | F_PATTERN | F_LENGTH | F_REPEAT)

static const struct {
    const char *name;
    unsigned field;
} field_names[] = {
    { "fonts", F_FONTS },
    { "color", F_COLOR },
    { "background", F_BACKGROUND },
    { "attributes", F_ATTRIBUTES },
    { "pad_above", F_PAD_ABOVE },
    { "pad_below", F_PAD_BELOW },
    { "marker", F_MARKER },
    { "pattern", F_PATTERN },
    { "length", F_LENGTH },
    { "repeat", F_REPEAT }
};

/* Where read_style puts what it reads. */
struct target {
    struct theme_style *style;
    struct theme_marker *marker; /* F_MARKER */
    struct theme_rule *rule;     /* F_PATTERN, F_LENGTH, F_REPEAT */
};

/*
 * Reads one field of a style mapping, whose full name, such as h1.color, is
 * name. A value that is invalid warns and is ignored (OP-130).
 */
static void read_field(struct reader *r, unsigned field, const char *name,
                       const struct yamltree_node *v, struct target *t)
{
    struct theme_style *st = t->style;

    switch (field) {
    case F_FONTS:
        if (read_fonts(r, name, v, &st->fonts)) {
            st->has_fonts = 1;
        }
        return;
    case F_COLOR:
    case F_BACKGROUND:
        if (!parse_color(v, field == F_COLOR ? &st->color
                                             : &st->background)) {
            warn_at(r, v, "'%s' must be a color: a name such as cyan or "
                    "bright_cyan, a number from 0 to 255, or #RRGGBB; "
                    IGNORED, name);
        }
        return;
    case F_ATTRIBUTES:
        if (!parse_attributes(v, &st->attributes)) {
            warn_at(r, v, "'%s' must be a list of attributes: bold, dim, "
                    "italic, underline or reverse; " IGNORED, name);
        }
        return;
    case F_PAD_ABOVE:
    case F_PAD_BELOW:
        if (!parse_number(v, INT_MIN, field == F_PAD_ABOVE ? &st->pad_above
                                                           : &st->pad_below)) {
            warn_at(r, v, "'%s' must be a whole number; " IGNORED, name);
        }
        return;
    case F_MARKER:
        /*
         * OP-131: an empty list gives no marker, so the config's is used
         * (OP-56); [""] is the marker that shows nothing.
         */
        if (read_strings(r, v, 0, &t->marker->marker)) {
            t->marker->has_marker = t->marker->marker.count > 0;
        } else {
            warn_at(r, v, "'%s' must be a list of markers, such as "
                    "[\"*\"]; " IGNORED, name);
        }
        return;
    case F_PATTERN:
        if (read_strings(r, v, 1, &t->rule->pattern)) {
            t->rule->has_pattern = 1;
        } else {
            warn_at(r, v, "'%s' must be a list of one or more strings, such "
                    "as [\"=\"]; " IGNORED, name);
        }
        return;
    case F_LENGTH:
    case F_REPEAT:
        if (!parse_number(v, 1, field == F_LENGTH ? &t->rule->length
                                                  : &t->rule->repeat)) {
            warn_at(r, v, "'%s' must be a whole number, 1 or more; " IGNORED,
                    name);
        }
        return;
    }
}

/*
 * Reads a style mapping, the value v of the key name, with the fields
 * allowed. Warns and returns 0 when v is not a mapping; otherwise the style
 * is defined, and each field is read on its own.
 */
static int read_style(struct reader *r, const char *name,
                      const struct yamltree_node *v, unsigned allowed,
                      struct target *t)
{
    size_t i;
    size_t k;

    if (v->kind != YAMLTREE_MAPPING) {
        if (allowed & F_PATTERN) {
            warn_at(r, v, "'%s' must be a mapping, such as { pattern: "
                    "[\"=\"] }; " IGNORED, name);
        } else {
            warn_at(r, v, "'%s' must be a mapping, such as { fonts: [Big] "
                    "}; " IGNORED, name);
        }
        return 0;
    }
    t->style->defined = 1;
    for (i = 0; i < v->count; i++) {
        const struct yamltree_pair *p = &v->pairs[i];
        const char *full = dotted(r, name,
                                  yamltree_excerpt(&r->t->arena, p->key));
        unsigned field = 0;

        for (k = 0; k < sizeof field_names / sizeof field_names[0]; k++) {
            if (yamltree_is(p->key, field_names[k].name)) {
                field = field_names[k].field;
            }
        }
        /* OP-130: an unknown key is ignored, with a warning. */
        if ((field & allowed) == 0) {
            warn_at(r, p->key, "unknown key '%s'; " IGNORED, full);
            continue;
        }
        read_field(r, field, full, p->value, t);
    }
    return 1;
}

/*
 * list_marker (OP-21, OP-58): a list with one style mapping per nesting
 * level, each with an optional marker list. An entry that is not a
 * mapping makes the whole key invalid, as one bad entry of a font list
 * does (OP-80, OP-131), since the levels are counted by position.
 */
static void read_markers(struct reader *r, const char *name,
                         const struct yamltree_node *v)
{
    const struct yamltree_node *bad = NULL;
    struct theme_marker *markers;
    size_t i;

    if (v->kind != YAMLTREE_SEQUENCE) {
        bad = v;
    } else {
        for (i = 0; i < v->count && bad == NULL; i++) {
            if (v->items[i]->kind != YAMLTREE_MAPPING) {
                bad = v->items[i];
            }
        }
    }
    if (bad != NULL) {
        warn_at(r, bad, "'%s' must be a list with one mapping per nesting "
                "level, such as [{ marker: [\"*\"] }]; " IGNORED, name);
        return;
    }
    markers = arena_calloc(&r->t->arena, v->count, sizeof *markers);
    for (i = 0; i < v->count; i++) {
        struct target t;

        t.style = &markers[i].style;
        t.marker = &markers[i];
        t.rule = NULL;
        read_style(r, name, v->items[i], STYLE_FIELDS | F_MARKER, &t);
    }
    r->t->markers = markers;
    r->t->marker_count = v->count;
}

/* spacing (OP-20, OP-26): line, paragraph and wrapped, as in the config. */
static void read_spacing(struct reader *r, const char *name,
                         const struct yamltree_node *v)
{
    struct theme_spacing *sp = &r->t->spacing;
    size_t i;

    if (v->kind != YAMLTREE_MAPPING) {
        warn_at(r, v, "'%s' must be a mapping with the keys line, paragraph "
                "and wrapped; " IGNORED, name);
        return;
    }
    for (i = 0; i < v->count; i++) {
        const struct yamltree_pair *p = &v->pairs[i];
        const char *full = dotted(r, name,
                                  yamltree_excerpt(&r->t->arena, p->key));
        int *dest = NULL;
        int *has = NULL;

        if (yamltree_is(p->key, "line")) {
            dest = &sp->line;
            has = &sp->has_line;
        } else if (yamltree_is(p->key, "paragraph")) {
            dest = &sp->paragraph;
            has = &sp->has_paragraph;
        } else if (yamltree_is(p->key, "wrapped")) {
            dest = &sp->wrapped;
            has = &sp->has_wrapped;
        }
        if (dest == NULL) {
            warn_at(r, p->key, "unknown key '%s'; " IGNORED, full);
        } else if (parse_number(p->value, INT_MIN, dest)) {
            *has = 1;
        } else {
            warn_at(r, p->value, "'%s' must be a whole number; " IGNORED,
                    full);
        }
    }
}

/* Reads the pair p, whose key stands for k and is written name. */
static void read_key(struct reader *r, const struct key *k, const char *name,
                     const struct yamltree_pair *p)
{
    const struct yamltree_node *v = p->value;
    struct theme *t = r->t;
    struct target target;

    switch (k->kind) {
    case K_DESCRIPTION:
        /* OP-39: shown by -l. */
        if (is_string(v)) {
            t->description = v->text;
        } else {
            warn_at(r, v, "'%s' must be a string; " IGNORED, name);
        }
        return;
    case K_DEFAULT:
        /* OP-131: a font list, as in the reference example. */
        read_fonts(r, name, v, &t->default_fonts);
        return;
    case K_MARKERS:
        read_markers(r, name, v);
        return;
    case K_RULE:
        target.style = &t->rule.style;
        target.marker = NULL;
        target.rule = &t->rule;
        read_style(r, name, v, RULE_FIELDS, &target);
        return;
    case K_SPACING:
        read_spacing(r, name, v);
        return;
    case K_STYLE:
        target.style = &t->styles[k->block][k->inl];
        target.marker = NULL;
        target.rule = NULL;
        read_style(r, name, v, STYLE_FIELDS, &target);
        return;
    case K_UNKNOWN:
        /* OP-130: an unknown key is ignored, with a warning. */
        warn_at(r, p->key, "unknown key '%s'; " IGNORED, name);
        return;
    }
}

/* ------------------------------------------------------------------ */
/* Reading a theme.                                                     */

/*
 * Frees a theme that failed, and returns NULL. t lives in its own arena, so
 * the arena is copied out first.
 */
static struct theme *invalid(struct theme *t)
{
    struct arena a = t->arena;

    arena_free(&a);
    return NULL;
}

struct theme *theme_parse(const char *text, size_t len, const char *name,
                          const char *origin)
{
    const struct yamltree_node *seen[SLOT_COUNT];
    struct yamltree_node *root;
    struct yamltree_error err;
    struct arena a;
    struct theme *t;
    struct reader r;
    size_t i;

    arena_init(&a);
    t = arena_calloc(&a, 1, sizeof *t);
    t->arena = a;
    t->name = arena_strdup(&t->arena, name);

    /*
     * OP-12, OP-130: a theme that cannot be parsed is invalid, as a config
     * file is (OP-80): one that libyaml rejects, or that holds a second
     * document, repeats a key, uses a list or a mapping as a key or nests
     * more than 1,000 levels deep (yamltree), or is not a mapping.
     */
    if (!yamltree_parse(&t->arena, text, len, &root, &err)) {
        diag_warn("%s:%zu:%zu: %s; skipping the invalid theme '%s'", origin,
                  err.line, err.column, err.text, name);
        return invalid(t);
    }
    /* An empty file, or one with only comments, defines nothing. */
    if (root == NULL || yamltree_is_null(root)) {
        return t;
    }
    if (root->kind != YAMLTREE_MAPPING) {
        diag_warn("%s:%zu:%zu: a theme must be a mapping of keys to values; "
                  "skipping the invalid theme '%s'",
                  origin, root->line, root->column, name);
        return invalid(t);
    }
    /*
     * OP-09, OP-130, OP-138: h1 and default.h1 are one key, and so are
     * bold, default.bold and paragraph.bold, so a theme that writes two
     * spellings of one key repeats it, which makes it invalid, as a key
     * written twice does.
     */
    for (i = 0; i < SLOT_COUNT; i++) {
        seen[i] = NULL;
    }
    for (i = 0; i < root->count; i++) {
        const struct yamltree_node *key = root->pairs[i].key;
        struct key k;
        int slot;

        if (!is_string(key)) {
            continue;
        }
        k = parse_key(key->text);
        if (k.kind == K_UNKNOWN) {
            continue;
        }
        slot = slot_of(&k);
        if (seen[slot] != NULL) {
            diag_warn("%s:%zu:%zu: duplicate key '%s', the same key as '%s' "
                      "(line %zu); skipping the invalid theme '%s'",
                      origin, key->line, key->column,
                      yamltree_excerpt(&t->arena, key),
                      yamltree_excerpt(&t->arena, seen[slot]),
                      seen[slot]->line, name);
            return invalid(t);
        }
        seen[slot] = key;
    }

    r.t = t;
    r.origin = origin;
    for (i = 0; i < root->count; i++) {
        const struct yamltree_pair *p = &root->pairs[i];
        struct key k;

        k.kind = K_UNKNOWN;
        if (is_string(p->key)) {
            k = parse_key(p->key->text);
        }
        read_key(&r, &k, yamltree_excerpt(&t->arena, p->key), p);
    }
    return t;
}

/*
 * Reads the whole file at path into a buffer from malloc, of *len bytes.
 * Returns NULL, with errno set, when it cannot.
 */
static char *read_file(const char *path, size_t *len)
{
    struct stat st;
    char *buf = NULL;
    size_t cap = 0;
    size_t n = 0;
    int fd = open(path, O_RDONLY);
    int e;

    if (fd < 0) {
        return NULL;
    }
    if (fstat(fd, &st) != 0) {
        goto fail;
    }
    if (S_ISDIR(st.st_mode)) {
        errno = EISDIR;
        goto fail;
    }
    for (;;) {
        ssize_t got;

        if (cap - n < 4096) {
            char *p;

            if (cap > SIZE_MAX / 2 - 8192) {
                diag_out_of_memory();
            }
            cap = cap * 2 + 8192;
            p = realloc(buf, cap);
            if (p == NULL) {
                diag_out_of_memory();
            }
            buf = p;
        }
        got = read(fd, buf + n, cap - n);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            goto fail;
        }
        if (got == 0) {
            break;
        }
        n += (size_t)got;
    }
    close(fd);
    *len = n;
    return buf;

fail:
    e = errno;
    free(buf);
    close(fd);
    errno = e;
    return NULL;
}

struct theme *theme_load(const char *path, const char *name)
{
    struct theme *t;
    size_t len;
    char *text = read_file(path, &len);

    if (text == NULL) {
        diag_warn("cannot read theme file %s: %s; skipping the theme '%s'",
                  path, strerror(errno), name);
        return NULL;
    }
    t = theme_parse(text, len, name, path);
    free(text);
    if (t != NULL) {
        t->path = arena_strdup(&t->arena, path);
    }
    return t;
}

/* Theme none (Settled): nothing defined, so the default font throughout. */
static const struct theme none_theme = { .name = "none" };

const struct theme *theme_none(void)
{
    return &none_theme;
}

void theme_free(struct theme *t)
{
    if (t != NULL && t != &none_theme) {
        /* t lives in its own arena, so the arena is copied out first. */
        struct arena a = t->arena;

        arena_free(&a);
    }
}

/* ------------------------------------------------------------------ */
/* The theme index (OP-132).                                            */

/*
 * base, a slash and name, in a. Slashes at the end of base are dropped; an
 * empty base gives name.
 */
static char *join(struct arena *a, const char *base, const char *name)
{
    size_t n = strlen(base);
    size_t m = strlen(name);
    char *s;

    if (n == 0) {
        return arena_strdup(a, name);
    }
    while (n > 1 && base[n - 1] == '/') {
        n--;
    }
    s = arena_alloc(a, n + m + 2);
    memcpy(s, base, n);
    if (n == 1 && base[0] == '/') {
        memcpy(s + 1, name, m + 1);
        return s;
    }
    s[n] = '/';
    memcpy(s + n + 1, name, m + 1);
    return s;
}

/* 1 when file ends with .yaml, in any case (OP-132). */
static int is_theme_file(const char *file, size_t len)
{
    static const char ext[] = EXTENSION;
    size_t i;

    if (len < EXTENSION_LENGTH) {
        return 0;
    }
    for (i = 0; i < EXTENSION_LENGTH; i++) {
        char c = file[len - EXTENSION_LENGTH + i];

        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != ext[i]) {
            return 0;
        }
    }
    return 1;
}

/* A theme file found in a folder. */
struct candidate {
    const char *key;  /* its name as names are matched */
    const char *name; /* its file name without the extension */
    const char *file; /* its file name */
    const char *dir;  /* the folder, as searched */
    const char *path; /* the file */
    size_t folder;    /* the folder's place in the search list */
};

struct builder {
    struct theme_index *idx;
    struct candidate *found; /* malloc'd */
    size_t count;
    size_t cap;
    size_t folder;
};

static void add_file(struct builder *b, const char *dir, const char *file)
{
    struct arena *a = &b->idx->arena;
    size_t len = strlen(file);
    struct candidate *c;
    struct stat st;
    char *path;
    char *name;

    /* A file named just .yaml has an empty name, which no list can hold. */
    if (!is_theme_file(file, len) || len == EXTENSION_LENGTH) {
        return;
    }
    path = join(a, dir, file);
    /*
     * A theme is a file. An entry that cannot be looked at stays, so that
     * reading it, if it is used, says what is wrong.
     */
    if (stat(path, &st) == 0 && !S_ISREG(st.st_mode)) {
        return;
    }
    name = arena_strndup(a, file, len - EXTENSION_LENGTH);
    if (b->count == b->cap) {
        size_t cap = b->cap == 0 ? 32 : b->cap * 2;
        struct candidate *found;

        if (cap > SIZE_MAX / sizeof *found) {
            diag_out_of_memory();
        }
        found = realloc(b->found, cap * sizeof *found);
        if (found == NULL) {
            diag_out_of_memory();
        }
        b->found = found;
        b->cap = cap;
    }
    c = &b->found[b->count++];
    c->key = fontdb_fold(a, name);
    c->name = name;
    c->file = arena_strdup(a, file);
    c->dir = dir;
    c->path = path;
    c->folder = b->folder;
}

/*
 * Searches the folder that a theme_paths entry names, as fontdb.c searches
 * a font folder (OP-54, OP-86, OP-122): base is the folder relative entries
 * start from, NULL when they name no folder (OP-82, OP-85).
 */
static void search(struct builder *b, const char *entry, const char *base,
                   int builtin)
{
    struct arena *a = &b->idx->arena;
    struct dirent *de;
    const char *why;
    char *dir;
    DIR *d;

    b->folder++;
    dir = fontdb_expand(a, entry, &why);
    if (dir == NULL) {
        diag_warn("theme folder '%s' is skipped: %s", entry, why);
        return;
    }
    if (dir[0] != '/') {
        if (base == NULL) {
            return;
        }
        dir = join(a, base, dir);
    }
    errno = 0;
    d = opendir(dir);
    if (d == NULL) {
        int e = errno != 0 ? errno : EIO;

        /* OP-86: a built-in folder that does not exist yet is silent. */
        if (builtin && e == ENOENT) {
            return;
        }
        diag_warn("cannot read theme folder '%s': %s; skipped", dir,
                  strerror(e));
        return;
    }
    /* OP-54: only the top level of the folder. */
    for (;;) {
        errno = 0;
        de = readdir(d);
        if (de == NULL) {
            if (errno != 0) {
                diag_warn("cannot read all of theme folder '%s': %s", dir,
                          strerror(errno));
            }
            break;
        }
        add_file(b, dir, de->d_name);
    }
    closedir(d);
}

/*
 * Orders the theme files by name, then by which one wins the name: the
 * first folder (OP-50), then, within one folder, the file name in byte
 * order (OP-132, as OP-121 for fonts).
 */
static int compare_found(const void *x, const void *y)
{
    const struct candidate *p = x;
    const struct candidate *q = y;
    int k = strcmp(p->key, q->key);

    if (k != 0) {
        return k;
    }
    if (p->folder != q->folder) {
        return p->folder < q->folder ? -1 : 1;
    }
    return strcmp(p->file, q->file);
}

/*
 * The warning for n files of one folder that have one name, c[0] the one
 * used (OP-132): "theme files 'Dark.yaml' and 'dark.yaml' in 'DIR' have the
 * same name; using 'Dark.yaml'".
 */
static const char *clash_text(struct arena *a, const struct candidate *c,
                              size_t n)
{
    size_t len = 64 + strlen(c[0].dir) + strlen(c[0].file);
    size_t i;
    char *s;

    for (i = 0; i < n; i++) {
        len += strlen(c[i].file) + 8;
    }
    s = arena_alloc(a, len);
    strcpy(s, "theme files ");
    for (i = 0; i < n; i++) {
        if (i > 0) {
            strcat(s, i + 1 == n ? " and " : ", ");
        }
        strcat(s, "'");
        strcat(s, c[i].file);
        strcat(s, "'");
    }
    strcat(s, " in '");
    strcat(s, c[0].dir);
    strcat(s, "' have the same name; using '");
    strcat(s, c[0].file);
    strcat(s, "'");
    return s;
}

void theme_index_open(struct theme_index *idx,
                      const struct config_paths *paths)
{
    struct builder b;
    size_t n = 0;
    size_t i = 0;

    arena_init(&idx->arena);
    idx->entries = NULL;
    idx->count = 0;
    memset(&b, 0, sizeof b);
    b.idx = idx;
    if (paths != NULL) {
        for (i = 0; i < paths->list.count; i++) {
            search(&b, paths->list.items[i], paths->dir, paths->builtin);
        }
    }
    if (b.count > 0) {
        qsort(b.found, b.count, sizeof *b.found, compare_found);
    }
    idx->entries = arena_calloc(&idx->arena, b.count > 0 ? b.count : 1,
                                sizeof *idx->entries);
    i = 0;
    while (i < b.count) {
        const struct candidate *c = &b.found[i];
        struct theme_entry *e = &idx->entries[n++];
        size_t same = 1;
        size_t j = i + 1;

        while (j < b.count && strcmp(b.found[j].key, c->key) == 0) {
            /* Files of later folders lose silently (OP-50). */
            if (b.found[j].folder == c->folder) {
                same++;
            }
            j++;
        }
        e->name = c->name;
        e->path = c->path;
        e->key = c->key;
        e->clash = same > 1 ? clash_text(&idx->arena, c, same) : NULL;
        i = j;
    }
    idx->count = n;
    free(b.found);
}

const struct theme_entry *theme_index_lookup(const struct theme_index *idx,
                                             const char *name)
{
    const struct theme_entry *found = NULL;
    struct arena a;
    const char *key;
    size_t lo = 0;
    size_t hi = idx->count;

    arena_init(&a);
    key = fontdb_fold(&a, name);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int k = strcmp(key, idx->entries[mid].key);

        if (k == 0) {
            found = &idx->entries[mid];
            break;
        }
        if (k < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    arena_free(&a);
    return found;
}

const struct theme *theme_index_load(struct theme_index *idx,
                                     const struct theme_entry *e)
{
    struct theme_entry *entry = &idx->entries[e - idx->entries];

    /* A theme file is read the first time it is used, then kept. */
    if (entry->state == UNREAD) {
        if (entry->clash != NULL) {
            diag_warn("%s", entry->clash);
        }
        entry->theme = theme_load(entry->path, entry->name);
        entry->state = entry->theme != NULL ? LOADED : FAILED;
    }
    return entry->theme;
}

void theme_index_free(struct theme_index *idx)
{
    size_t i;

    for (i = 0; i < idx->count; i++) {
        theme_free(idx->entries[i].theme);
    }
    arena_free(&idx->arena);
    idx->entries = NULL;
    idx->count = 0;
}

/* ------------------------------------------------------------------ */
/* Choosing the run's theme (OP-12, OP-42, OP-133).                     */

struct resolver {
    struct theme_index *idx;
    const struct config *cfg;
    theme_ask_fn ask;
    void *ask_ctx;
};

/*
 * The theme that one entry of the list gives, or NULL, after a warning,
 * when it gives none. from_config is set for the config's default_theme.
 */
static const struct theme *try_entry(const struct resolver *rs,
                                     const char *name, int from_config)
{
    const struct theme_entry *e;

    if (strcmp(name, "none") == 0) {
        return theme_none();
    }
    if (strcmp(name, "ask") == 0) {
        /*
         * OP-42: with no terminal at all, ask is skipped with a warning,
         * like an unavailable theme.
         */
        if (rs->ask == NULL) {
            diag_warn("cannot ask for a theme without a terminal; skipping "
                      "ask");
            return NULL;
        }
        /* OP-161: a prompt that gives no theme has said why. */
        e = rs->ask(rs->ask_ctx, rs->idx);
        if (e == NULL) {
            return NULL;
        }
        return theme_index_load(rs->idx, e);
    }
    if (strcmp(name, "default") == 0) {
        /*
         * OP-133: default in default_theme would name itself; as default
         * in the config's font list means the built-in font (OP-53), it
         * means the built-in theme, none.
         */
        if (from_config) {
            return theme_none();
        }
        return try_entry(rs, rs->cfg->default_theme, 1);
    }
    e = theme_index_lookup(rs->idx, name);
    /* OP-12: the warning says whether the theme is missing or invalid. */
    if (e == NULL) {
        diag_warn("theme '%s' was not found; skipping it", name);
        return NULL;
    }
    return theme_index_load(rs->idx, e);
}

const struct theme *theme_resolve(struct theme_index *idx,
                                  const char *const *names, size_t count,
                                  const struct config *cfg, theme_ask_fn ask,
                                  void *ask_ctx)
{
    static const char *const ask_list[] = { "ask" };
    static const char *const default_list[] = { "default" };
    struct resolver rs;
    size_t i;

    rs.idx = idx;
    rs.cfg = cfg;
    rs.ask = ask;
    rs.ask_ctx = ask_ctx;
    /*
     * Settled: with no -t or -a, the config decides: ask when
     * ask_for_theme is yes, otherwise default_theme.
     */
    if (count == 0) {
        names = cfg->ask_for_theme ? ask_list : default_list;
        count = 1;
    }
    /* Settled: the first available theme wins. */
    for (i = 0; i < count; i++) {
        const struct theme *t = try_entry(&rs, names[i], 0);

        if (t != NULL) {
            return t;
        }
    }
    /* OP-133: when none can be used, theme none, with a warning. */
    diag_warn("no theme could be used; using theme none");
    return theme_none();
}
