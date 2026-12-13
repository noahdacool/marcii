/*
 * style: what each piece of text is drawn with (SPEC.md § Themes; § Fonts,
 * layout overrides; § Architecture, Style; OP-03, OP-04, OP-05, OP-09,
 * OP-47, OP-49, OP-53, OP-56, OP-58, OP-134 to OP-137).
 *
 * style_open resolves the run's default font once (§ Architecture, run
 * sequence, step 6). Then each run of a block gets a style: a font chain,
 * colors, attributes and padding, from the theme's style table.
 *
 * Style keys (OP-09, OP-58, OP-134, OP-138). A run looks up the key of its
 * block and its inline kind, such as h1.bold or paragraph.bold. When the
 * theme does not define it, the run takes the block's own style, h1 or
 * paragraph, and when the theme does not define that either, the default
 * style: the default font, with no color or padding. A nested style is a
 * case of its own: h1.bold bears no relation to paragraph.bold, which a
 * theme may also write as bold (OP-138), so bold text in a heading or a
 * list item never takes bold. A theme may define list.bold without list,
 * which leaves other list text in the default style. A code block's lines
 * take code_block, since code_block takes no inline kind (OP-131), and a
 * paragraph inside a list item is list text (OP-137).
 *
 * Font chains (OP-03, OP-49, OP-53). A style's chain is its fonts list with
 * every font that loads, in order, then the resolved default font, the
 * implicit last entry of every list. The special entry default refers one
 * layer down:
 *
 *   in an element's list   the resolved default font: -f, then the
 *                          theme's default list, then the config's
 *   in -f                  the theme's default list, then the config's
 *   in the theme's default the config's default list
 *   in the config's        the built-in Standard font (OP-53)
 *
 * Every one of these lists ends, implicitly, in default, so the resolved
 * default font is the first font that loads along -f, the theme's list and
 * the config's, and the built-in Standard font when none does (OP-136;
 * OP-05 warns when a font on the way failed). A layout belongs to the entry that gives it, in that one
 * use (OP-47, OP-49): following default down the layers, the first layout
 * found from the top wins, and with none, the font's own applies. -f may
 * also name ask, which asks the user for a font (OP-42), and every list may
 * name the pseudo-font none, which prints characters as they are (OP-18,
 * OP-135).
 *
 * Fonts are found through fontdb, which reads each one the first time it is
 * used and warns about one that is missing (OP-43); a style is made the
 * first time it is asked for, so the fonts of elements a document never
 * uses are never read.
 */
#ifndef MARCII_STYLE_H
#define MARCII_STYLE_H

#include <stddef.h>

#include "arena.h"
#include "args.h"
#include "config.h"
#include "figfont.h"
#include "fontdb.h"
#include "markdown.h"
#include "smush.h"
#include "theme.h"

/* One font of a chain: a font plus the layout this use gives it (FontRef). */
struct style_font {
    const struct figfont *font; /* NULL for the pseudo-font none, which
                                   prints characters as they are (OP-18) */
    enum smush_layout layout;   /* SMUSH_DEFAULT: the font's own (OP-48) */
};

/*
 * A font chain, as the missing-glyph order reads it (OP-03): the fonts of
 * the element's list that loaded, the first one the current font, then the
 * resolved default font, the implicit last entry. The list stops at none,
 * since none has every character.
 */
struct style_chain {
    const struct style_font *fonts;
    size_t count;
    struct style_font default_font; /* with the layout this list's implicit
                                       last entry gives it (OP-49) */
};

/* A style (§ Architecture, key data structures). */
struct style {
    const char *key;      /* the theme key it comes from, such as "h1.bold",
                             or "default" for the default style */
    struct style_chain chain;
    struct theme_color color;
    struct theme_color background;
    unsigned attributes;  /* THEME_ATTR_* bits */
    int pad_above;        /* blank lines; may be negative (OP-59) */
    int pad_below;
};

/* The list marker of one nesting level (OP-21, OP-56, OP-58). */
struct style_marker {
    struct style style;
    int level;                  /* the list_marker entry used, counted from
                                   0; -1 when the theme gives none */
    struct config_list markers; /* the strings to try, in order (OP-56):
                                   the entry's, else the config's */
};

/* The horizontal rule (OP-19). */
struct style_rule {
    struct style style;         /* colors and padding; a rule is printed
                                   as characters, so its chain is empty */
    struct config_list pattern; /* one or more strings, none empty: one per
                                   line; "-" when the theme gives none */
    int length;                 /* printed characters; 0: to the width */
    int repeat;                 /* how often the pattern repeats: 1 or
                                   more */
};

/* Blank rendered lines between lines (OP-20, OP-26, OP-59). */
struct style_spacing {
    int line;      /* after a single newline */
    int paragraph; /* after one or more blank lines */
    int wrapped;   /* between the pieces of one wrapped line */
};

/*
 * Asks the user to choose a font for -f ask (OP-42), as prompt.c does: a
 * numbered list of db's fonts. It may read the fonts it lists, for their
 * descriptions. Returns the name of the font chosen, or NULL when none was
 * chosen, after a warning that says why (OP-161).
 */
typedef const char *(*style_ask_fn)(void *ctx, struct fontdb *db);

/*
 * The styles of one run. The members are the module's own, except
 * default_font, the resolved default font, which may be read.
 */
struct styles {
    const struct theme *theme;
    const struct config *cfg;
    struct fontdb *db;
    struct style_font default_font;
    struct style *table[THEME_BLOCK_COUNT][THEME_INLINE_COUNT];
    struct style_marker **markers; /* one per list_marker entry, or one
                                      when the theme gives none */
    struct style_rule *rule;
    struct arena arena;
};

/*
 * Resolves the default font (§ Architecture, run sequence, step 6) from
 * fonts[0 .. font_count), -f's list, the theme's default list and cfg's
 * default_font, and prepares the styles of theme. ask answers -f ask; with
 * ask NULL, there is no terminal, and ask is skipped with a warning, as an
 * unavailable font is (OP-42); when it returns NULL, ask is skipped, and
 * ask has said why (OP-161). theme, cfg and db must outlive s. Free s with
 * style_close.
 */
void style_open(struct styles *s, const struct theme *theme,
                const struct args_font *fonts, size_t font_count,
                const struct config *cfg, struct fontdb *db,
                style_ask_fn ask, void *ask_ctx);

/*
 * OP-09, OP-58, OP-134: the key of theme t whose style a run of inline kind
 * i inside block b takes, in *ob and *oi: b.i, else b, else
 * (THEME_DEFAULT, THEME_PLAIN), the default style.
 */
void style_lookup(const struct theme *t, enum theme_block b,
                  enum theme_inline i, enum theme_block *ob,
                  enum theme_inline *oi);

/*
 * The block whose keys the text of block b looks up: a heading's level, a
 * paragraph, a list item's text (a paragraph inside a list item included,
 * OP-137) or a code block. THEME_DEFAULT for a rule or a directive, which
 * hold no text.
 */
enum theme_block style_block(const struct md_block *b);

/* The inline kind of a run (OP-58). */
enum theme_inline style_inline(enum md_run_kind kind);

/* The style that a run of inline kind i in block b takes. */
const struct style *style_get(struct styles *s, enum theme_block b,
                              enum theme_inline i);

/* The style of the run r in the block b. */
const struct style *style_run(struct styles *s, const struct md_block *b,
                              const struct md_run *r);

/*
 * The marker of a list item nested depth lists deep, 0 for a top-level
 * item (md_block.depth). Levels repeat when the theme gives fewer entries
 * (OP-58).
 */
const struct style_marker *style_marker(struct styles *s, int depth);

/* The horizontal rule. */
const struct style_rule *style_rule(struct styles *s);

/* The spacing: the theme's values where it gives them, else the config's. */
struct style_spacing style_spacing(const struct styles *s);

/* Frees everything style_open and the lookups made. */
void style_close(struct styles *s);

#endif
