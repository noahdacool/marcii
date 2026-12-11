/*
 * render: drawing text in fonts (SPEC.md § Fonts; § Architecture, Render;
 * OP-03, OP-18, OP-22, OP-25, OP-72, OP-123, OP-124, OP-135, OP-145).
 *
 * The missing-glyph order (OP-03) picks which font of a font chain draws
 * each character, and with which glyph. For each character it tries, in
 * order:
 *
 *   1. the current font's glyph for the character;
 *   2. for a letter, the same font's glyph for its other case, since many
 *      fonts have only capitals;
 *   3. steps 1 and 2 in each later font of the element's list;
 *   4. steps 1 and 2 in the resolved default font, the implicit last entry
 *      of every list;
 *   5. otherwise a gap the width of a space. The character is never
 *      silently dropped: the first time it cannot be drawn, a warning names
 *      it (OP-124).
 *
 * An empty FIGcharacter, which the FIGfont standard lets a font put where
 * it does not define a character, counts as missing (OP-123). Bytes that
 * are not UTF-8 are missing glyphs too: one gap per maximal subpart, with a
 * warning (OP-22, OP-72).
 *
 * A line of text is drawn as a tile (OP-25, OP-145): its characters, each
 * picked from its own style's chain, are grouped into figures of one font
 * in one layout, smushed by smush.c as figlet smushes them, a space being
 * a character like any other. A change of font or of layout starts a new
 * figure, set beside the one before without smushing, and so does a
 * character that none prints as itself (OP-18) or a gap, both one row
 * high. Every figure sits on the line's baseline. The layout decides which
 * characters make a line (layout.c).
 */
#ifndef MARCII_RENDER_H
#define MARCII_RENDER_H

#include <stddef.h>
#include <stdint.h>

#include "arena.h"
#include "figfont.h"
#include "smush.h"
#include "style.h"

/*
 * A font chain, as the missing-glyph order reads it: the fonts of an
 * element's list that loaded, in order, the first of them the current font,
 * then the resolved default font, the implicit last entry of every list
 * (OP-03). Which fonts these are is the style module's business. A NULL
 * font is the pseudo-font none (OP-18, OP-135).
 */
struct render_chain {
    const struct figfont *const *fonts;
    size_t count;                       /* 0 when none loaded: the default
                                           font is then the current font */
    const struct figfont *default_font; /* NULL for none */
};

/* What draws one character. */
struct render_pick {
    int gap;      /* 1 when no font of the chain has the character, so a
                     gap is left (OP-03, step 5) */
    int plain;    /* 1 when the pseudo-font none draws it as itself; glyph
                     is then NULL (OP-18) */
    size_t font;  /* the font that draws it, as render_font numbers the
                     chain. For a gap, the font whose space glyph gives the
                     gap its width (OP-124) */
    const struct figfont_glyph *glyph;
                  /* the glyph drawn: the character's own, or its other
                     case's. For a gap, that space glyph; NULL when no font
                     of the chain has a space either, and the gap is one
                     column wide (OP-124) */
};

/*
 * The font at place i of chain: 0 to count - 1 for the element's fonts,
 * count for the default font. NULL past that.
 */
const struct figfont *render_font(const struct render_chain *chain,
                                  size_t i);

/*
 * OP-03, steps 1 and 2, in one font: the font's glyph for c, or, for a
 * letter, for its other case. NULL when the font has neither, or only
 * empty ones (OP-123).
 */
const struct figfont_glyph *render_glyph(const struct figfont *font,
                                         uint32_t c);

/*
 * OP-03: picks what draws the character c, a Unicode scalar value. A gap
 * gives a warning the first time each character cannot be drawn (OP-124).
 */
void render_pick(const struct render_chain *chain, uint32_t c,
                 struct render_pick *out);

/*
 * Picks what draws each character of the UTF-8 text s[0..len), in order:
 * one pick per character, and one gap per maximal subpart of bytes that are
 * not UTF-8, with a warning (OP-22, OP-72). Returns how many picks there
 * are, and stores them, allocated from a, in *picks.
 */
size_t render_picks(const struct render_chain *chain, const char *s,
                    size_t len, struct arena *a, struct render_pick **picks);

/* ------------------------------------------------------------------ */
/* Tiles.                                                               */

/* One character of a line, as the layout gives it. */
struct render_char {
    uint32_t c;                       /* a Unicode scalar value, or
                                         UTF8_INVALID for bytes that are
                                         not UTF-8, which draw a gap */
    const char *bytes;                /* UTF8_INVALID: those bytes, which
                                         the warning names */
    size_t nbytes;
    const struct style_chain *chain;  /* the fonts that draw it */
};

/* RENDER_TAIL fills the second column of a wide character (OP-71). */
#define RENDER_TAIL UINT32_C(0xFFFFFFFE)

/* One column of one row of a tile. */
struct render_cell {
    uint32_t ch;        /* the character shown: ' ' when blank (a
                           hardblank shows as one), or RENDER_TAIL */
    const char *marks;  /* NULL, or characters of no width drawn after ch,
                           in UTF-8, such as a combining accent in text
                           that none draws */
    long owner;         /* the index of the character that drew the cell,
                           among those given to the tile; -1 for none */
};

/*
 * A drawn piece of a line (§ Architecture, key data structures: Tile):
 * height rows of width cells, row after row, every font of it on one
 * baseline (OP-25).
 */
struct render_tile {
    size_t width;
    int height;               /* 1 or more */
    int baseline;             /* rows from the top down to the baseline:
                                 1 to height */
    struct render_cell *cells;
};

/* The cell in row r, column c of tile t. */
struct render_cell *render_cell_at(const struct render_tile *t, int r,
                                   size_t c);

struct render_segment;

/*
 * A tile being drawn, one character at a time, so that the layout can see
 * how wide the piece grows before it wraps the line. Its memory comes from
 * the arena given to render_line_begin.
 */
struct render_line {
    struct arena *arena;
    struct render_segment *segs; /* side by side, left to right */
    size_t nsegs;
    size_t cap;

    /* The chain of the character added last, as render_pick reads it. */
    const struct style_chain *chain;
    struct render_chain view;
    const struct figfont **view_fonts;
    size_t view_cap;
};

void render_line_begin(struct render_line *l, struct arena *a);

/*
 * Adds the character ch after those added so far. owner is the index its
 * cells carry (render_cell.owner). The first time a character cannot be
 * drawn, a warning names it (OP-03, OP-124).
 */
void render_line_add(struct render_line *l, const struct render_char *ch,
                     long owner);

/* The width of the piece so far, in columns. */
size_t render_line_width(const struct render_line *l);

/*
 * The piece drawn as a tile. A piece with nothing in it is one blank row,
 * width 0, unless empty_font gives it that font's height and baseline (an
 * empty line of text is as tall as its font); NULL, or none, makes it one
 * row high.
 */
void render_line_tile(const struct render_line *l,
                      const struct figfont *empty_font,
                      struct render_tile *out);

/*
 * Draws chars[0..n) as one tile, the cells of chars[i] owned by i, as
 * render_line_add and render_line_tile do.
 */
void render_tile(const struct render_char *chars, size_t n,
                 const struct figfont *empty_font, struct arena *a,
                 struct render_tile *out);

#endif
