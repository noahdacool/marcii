/*
 * style: what each piece of text is drawn with. See style.h.
 */
#include "style.h"

#include <string.h>

#include "diag.h"

/* The layers of the default font (OP-49), top first. */
enum layer {
    LAYER_CLI,    /* -f */
    LAYER_THEME,  /* the theme's default list */
    LAYER_CONFIG  /* the config's default_font */
};

/* OP-48: a layout as smush.c takes it; with none given, the font's own. */
static enum smush_layout to_smush(enum config_layout layout)
{
    switch (layout) {
    case CONFIG_LAYOUT_FULL:
        return SMUSH_FULL;
    case CONFIG_LAYOUT_KERN:
        return SMUSH_KERN;
    case CONFIG_LAYOUT_SMUSH:
        return SMUSH_SMUSH;
    case CONFIG_LAYOUT_UNSET:
    case CONFIG_LAYOUT_DEFAULT:
        break;
    }
    return SMUSH_DEFAULT;
}

/*
 * -f's layout as a font list's. ARGS_LAYOUT_UNSET is kept apart from
 * ARGS_LAYOUT_DEFAULT, as CONFIG_LAYOUT_UNSET is (OP-49).
 */
static enum config_layout from_args(enum args_layout layout)
{
    switch (layout) {
    case ARGS_LAYOUT_FULL:
        return CONFIG_LAYOUT_FULL;
    case ARGS_LAYOUT_KERN:
        return CONFIG_LAYOUT_KERN;
    case ARGS_LAYOUT_SMUSH:
        return CONFIG_LAYOUT_SMUSH;
    case ARGS_LAYOUT_DEFAULT:
        return CONFIG_LAYOUT_DEFAULT;
    case ARGS_LAYOUT_UNSET:
        break;
    }
    return CONFIG_LAYOUT_UNSET;
}

/*
 * The special font names (OP-49, OP-135, OP-42), matched exactly, in lower
 * case, as other fixed values are (OP-94).
 */
static int is_default(const char *name)
{
    return strcmp(name, "default") == 0;
}

static int is_none(const char *name)
{
    return strcmp(name, "none") == 0;
}

/* ------------------------------------------------------------------ */
/* The default font (OP-03, OP-05, OP-49, OP-53, OP-136).               */

struct walker {
    struct styles *s;
    const struct args_font *cli; /* -f's list */
    size_t cli_count;
    style_ask_fn ask;
    void *ask_ctx;
    int failed; /* a font on the way could not be used */
};

static size_t layer_count(const struct walker *w, enum layer layer)
{
    switch (layer) {
    case LAYER_CLI:
        return w->cli_count;
    case LAYER_THEME:
        return w->s->theme->default_fonts.count;
    case LAYER_CONFIG:
        return w->s->cfg->default_font.count;
    }
    return 0;
}

static void layer_entry(const struct walker *w, enum layer layer, size_t i,
                        const char **name, enum config_layout *layout)
{
    const struct config_font *f;

    if (layer == LAYER_CLI) {
        *name = w->cli[i].name;
        *layout = from_args(w->cli[i].layout);
        return;
    }
    f = layer == LAYER_THEME ? &w->s->theme->default_fonts.items[i]
                             : &w->s->cfg->default_font.items[i];
    *name = f->name;
    *layout = f->layout;
}

static void set_font(struct style_font *out, const struct figfont *font,
                     enum config_layout layout)
{
    out->font = font;
    out->layout = to_smush(layout);
}

/*
 * Finds the default font in layer and the layers below it, into *out.
 * inherited is the layout a default entry above gave, if any.
 */
static void walk(struct walker *w, enum layer layer,
                 enum config_layout inherited, struct style_font *out)
{
    struct fontdb *db = w->s->db;
    size_t count = layer_count(w, layer);
    size_t i;

    for (i = 0; i < count; i++) {
        const struct figfont *font;
        enum config_layout layout;
        const char *name;

        layer_entry(w, layer, i, &name, &layout);
        /*
         * OP-49: following default down the layers, the first layout
         * found, starting from the top, wins.
         */
        if (inherited != CONFIG_LAYOUT_UNSET) {
            layout = inherited;
        }
        /*
         * OP-49: default refers one layer down. OP-53: in the config's
         * list, it is the built-in Standard font, the ultimate default.
         */
        if (is_default(name)) {
            if (layer == LAYER_CONFIG) {
                set_font(out, fontdb_builtin(db), layout);
            } else {
                walk(w, (enum layer)(layer + 1), layout, out);
            }
            return;
        }
        /* OP-18, OP-135: the pseudo-font none prints characters raw. */
        if (is_none(name)) {
            set_font(out, NULL, layout);
            return;
        }
        /* Settled: -f may name ask (OP-42). */
        if (layer == LAYER_CLI && strcmp(name, "ask") == 0) {
            name = w->ask != NULL ? w->ask(w->ask_ctx, db) : NULL;
            /*
             * OP-42: with no terminal, ask is skipped with a warning, like
             * an unavailable font.
             */
            if (name == NULL) {
                diag_warn("cannot ask for a font without a terminal; "
                          "skipping ask");
                w->failed = 1;
                continue;
            }
        }
        /* Settled: the first font that loads is used. */
        font = fontdb_find(db, name);
        if (font != NULL) {
            set_font(out, font, layout);
            return;
        }
        w->failed = 1;
    }
    /*
     * OP-03, OP-136: the default font is the implicit last entry of every
     * list, so each layer's list ends in default, one layer down (OP-49).
     */
    if (layer != LAYER_CONFIG) {
        walk(w, (enum layer)(layer + 1), inherited, out);
        return;
    }
    /*
     * OP-53: the config's list ends in the built-in Standard font. OP-05,
     * OP-136: when a font on the way could not be loaded, it is the font of
     * last resort, with a warning; lists that name no font reach it
     * silently.
     */
    if (w->failed) {
        diag_warn("no default font could be loaded; using the built-in "
                  "Standard font");
    }
    set_font(out, fontdb_builtin(db), inherited);
}

void style_open(struct styles *s, const struct theme *theme,
                const struct args_font *fonts, size_t font_count,
                const struct config *cfg, struct fontdb *db,
                style_ask_fn ask, void *ask_ctx)
{
    struct walker w;
    size_t slots;

    memset(s, 0, sizeof *s);
    arena_init(&s->arena);
    s->theme = theme;
    s->cfg = cfg;
    s->db = db;
    slots = theme->marker_count > 0 ? theme->marker_count : 1;
    s->markers = arena_calloc(&s->arena, slots, sizeof *s->markers);

    /*
     * Settled: -f overrides the theme's default font, which overrides the
     * config's; each falls back to the one below (OP-49).
     */
    w.s = s;
    w.cli = fonts;
    w.cli_count = font_count;
    w.ask = ask;
    w.ask_ctx = ask_ctx;
    w.failed = 0;
    walk(&w, LAYER_CLI, CONFIG_LAYOUT_UNSET, &s->default_font);
}

/* ------------------------------------------------------------------ */
/* Style keys (OP-09, OP-58, OP-134).                                   */

static int is_heading(enum theme_block b)
{
    return b >= THEME_H1 && b <= THEME_H6;
}

void style_lookup(const struct theme *t, enum theme_block b,
                  enum theme_inline i, enum theme_block *ob,
                  enum theme_inline *oi)
{
#define DEFINED(bb, ii) (t->styles[bb][ii].defined)
#define FOUND(bb, ii)                                                   \
    do {                                                                \
        *ob = (bb);                                                     \
        *oi = (ii);                                                     \
        return;                                                         \
    } while (0)

    /*
     * OP-134: a code block's lines are code: code_block, else default
     * text's code.
     */
    if (b == THEME_CODE_BLOCK) {
        if (DEFINED(THEME_CODE_BLOCK, THEME_PLAIN)) {
            FOUND(THEME_CODE_BLOCK, THEME_PLAIN);
        }
        b = THEME_DEFAULT;
        i = THEME_CODE;
    }
    /* OP-09: bold inside an h1 is styled by h1.bold. */
    if (i != THEME_PLAIN && b != THEME_DEFAULT && DEFINED(b, i)) {
        FOUND(b, i);
    }
    /* OP-09: without h1.bold, the text simply gets the h1 style. */
    if (is_heading(b) && DEFINED(b, THEME_PLAIN)) {
        FOUND(b, THEME_PLAIN);
    }
    /*
     * OP-134: in body text, and in a block with no key of its own, the
     * top-level inline keys apply: bold is default.bold (OP-09).
     */
    if (i != THEME_PLAIN && DEFINED(THEME_DEFAULT, i)) {
        FOUND(THEME_DEFAULT, i);
    }
    if (b != THEME_DEFAULT && DEFINED(b, THEME_PLAIN)) {
        FOUND(b, THEME_PLAIN);
    }
    /* Settled: text with no mapping of its own takes the default font. */
    FOUND(THEME_DEFAULT, THEME_PLAIN);

#undef FOUND
#undef DEFINED
}

enum theme_block style_block(const struct md_block *b)
{
    switch (b->type) {
    case MD_HEADING:
        if (b->level >= 1 && b->level <= 6) {
            return (enum theme_block)(THEME_H1 + b->level - 1);
        }
        return THEME_DEFAULT;
    case MD_PARAGRAPH:
        /* OP-134: a paragraph inside a list item is the item's text. */
        return b->depth > 0 ? THEME_LIST : THEME_PARAGRAPH;
    case MD_ITEM:
        return THEME_LIST;
    case MD_CODE_BLOCK:
        return THEME_CODE_BLOCK;
    case MD_RULE:
    case MD_DIRECTIVE:
        break;
    }
    return THEME_DEFAULT;
}

enum theme_inline style_inline(enum md_run_kind kind)
{
    switch (kind) {
    case MD_ITALIC:
        return THEME_ITALIC;
    case MD_BOLD:
        return THEME_BOLD;
    case MD_BOLD_ITALIC:
        return THEME_BOLD_ITALIC;
    case MD_CODE:
        return THEME_CODE;
    case MD_PLAIN:
        break;
    }
    return THEME_PLAIN;
}

/* ------------------------------------------------------------------ */
/* Making styles.                                                       */

/*
 * The chain of a fonts list (OP-03, OP-49): each font that loads, with the
 * layout its entry gives, then the resolved default font.
 */
static void build_chain(struct styles *s, const struct theme_style *ts,
                        struct style_chain *out)
{
    size_t count = ts->has_fonts ? ts->fonts.count : 0;
    struct style_font *f = arena_calloc(&s->arena, count + 1, sizeof *f);
    size_t n = 0;
    size_t i;

    for (i = 0; i < count; i++) {
        const struct config_font *e = &ts->fonts.items[i];

        if (is_default(e->name)) {
            /*
             * OP-49: the resolved default font. A layout on this entry is
             * the first found from the top, so it wins over the layers'.
             */
            f[n].font = s->default_font.font;
            f[n].layout = e->layout != CONFIG_LAYOUT_UNSET
                              ? to_smush(e->layout)
                              : s->default_font.layout;
        } else if (is_none(e->name)) {
            f[n].font = NULL;
            f[n].layout = SMUSH_DEFAULT;
        } else {
            /* OP-43: a font that is missing warns, and the next is used. */
            const struct figfont *font = fontdb_find(s->db, e->name);

            if (font == NULL) {
                continue;
            }
            f[n].font = font;
            /* OP-47, OP-49: the layout belongs to this entry alone. */
            f[n].layout = to_smush(e->layout);
        }
        /* OP-18, OP-135: none draws every character, so the list ends. */
        if (f[n++].font == NULL) {
            break;
        }
    }
    out->fonts = f;
    out->count = n;
    out->default_font = s->default_font;
}

/* Fills st from the theme's style ts, under the key name key. */
static void fill(struct styles *s, struct style *st, const char *key,
                 const struct theme_style *ts)
{
    st->key = key;
    build_chain(s, ts, &st->chain);
    st->color = ts->color;
    st->background = ts->background;
    st->attributes = ts->attributes;
    st->pad_above = ts->pad_above;
    st->pad_below = ts->pad_below;
}

const struct style *style_get(struct styles *s, enum theme_block b,
                              enum theme_inline i)
{
    style_lookup(s->theme, b, i, &b, &i);
    /* Made the first time it is asked for, so fonts load on first use. */
    if (s->table[b][i] == NULL) {
        struct style *st = arena_calloc(&s->arena, 1, sizeof *st);

        fill(s, st, theme_key_name(b, i), &s->theme->styles[b][i]);
        s->table[b][i] = st;
    }
    return s->table[b][i];
}

const struct style *style_run(struct styles *s, const struct md_block *b,
                              const struct md_run *r)
{
    return style_get(s, style_block(b), style_inline(r->kind));
}

const struct style_marker *style_marker(struct styles *s, int depth)
{
    const struct theme *t = s->theme;
    size_t level = 0;
    struct style_marker *m;

    /* OP-58: levels repeat when the list is nested deeper. */
    if (t->marker_count > 0 && depth > 0) {
        level = (size_t)depth % t->marker_count;
    }
    if (s->markers[level] != NULL) {
        return s->markers[level];
    }
    m = arena_calloc(&s->arena, 1, sizeof *m);
    if (t->marker_count > 0) {
        const struct theme_marker *e = &t->markers[level];

        fill(s, &m->style, "list_marker", &e->style);
        m->level = (int)level;
        /* OP-56: when the theme gives no marker, the config's is used. */
        m->markers = e->has_marker ? e->marker : s->cfg->list_marker;
    } else {
        /* No list_marker: markers have no mapping of their own. */
        fill(s, &m->style, "default",
             &t->styles[THEME_DEFAULT][THEME_PLAIN]);
        m->level = -1;
        m->markers = s->cfg->list_marker;
    }
    s->markers[level] = m;
    return m;
}

const struct style_rule *style_rule(struct styles *s)
{
    static const char *const dash[] = { "-" };
    const struct theme_rule *tr = &s->theme->rule;
    struct theme_style plain = tr->style;
    struct style_rule *r;
    const char **pattern;
    size_t n = 0;
    size_t i;

    if (s->rule != NULL) {
        return s->rule;
    }
    r = arena_calloc(&s->arena, 1, sizeof *r);
    /* OP-19: a rule is printed as characters, with no font. */
    plain.has_fonts = 0;
    fill(s, &r->style, "hr", &plain);
    /* OP-19: empty strings are ignored; with no pattern, the rule is -. */
    pattern = arena_calloc(&s->arena, tr->has_pattern ? tr->pattern.count : 1,
                           sizeof *pattern);
    for (i = 0; tr->has_pattern && i < tr->pattern.count; i++) {
        if (tr->pattern.items[i][0] != '\0') {
            pattern[n++] = tr->pattern.items[i];
        }
    }
    if (n > 0) {
        r->pattern.items = pattern;
        r->pattern.count = n;
    } else {
        r->pattern.items = dash;
        r->pattern.count = 1;
    }
    /* OP-19: without a length, the line runs to the width; repeat is 1. */
    r->length = tr->length;
    r->repeat = tr->repeat > 0 ? tr->repeat : 1;
    s->rule = r;
    return r;
}

struct style_spacing style_spacing(const struct styles *s)
{
    const struct theme_spacing *t = &s->theme->spacing;
    struct style_spacing sp;

    /* OP-20, OP-26: a theme may override the config's spacing values. */
    sp.line = t->has_line ? t->line : s->cfg->spacing.line;
    sp.paragraph = t->has_paragraph ? t->paragraph : s->cfg->spacing.paragraph;
    sp.wrapped = t->has_wrapped ? t->wrapped : s->cfg->spacing.wrapped;
    return sp;
}

void style_close(struct styles *s)
{
    arena_free(&s->arena);
    memset(s, 0, sizeof *s);
}
