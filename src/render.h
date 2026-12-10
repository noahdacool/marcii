/*
 * render: drawing text in fonts (SPEC.md § Fonts; § Architecture, Render;
 * OP-03, OP-22, OP-72, OP-123, OP-124).
 *
 * So far this module holds the missing-glyph order (OP-03): which font of
 * a font chain draws each character, and with which glyph. For each
 * character it tries, in order:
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
 * Drawing the glyphs picked here as tiles, each font's run smushed by its
 * layout and a character from another font set beside its neighbors
 * without smushing (OP-03, OP-25), comes with smush.c (M3) and layout
 * (M9).
 */
#ifndef MARCII_RENDER_H
#define MARCII_RENDER_H

#include <stddef.h>
#include <stdint.h>

#include "arena.h"
#include "figfont.h"

/*
 * A font chain, as the missing-glyph order reads it: the fonts of an
 * element's list that loaded, in order, the first of them the current font,
 * then the resolved default font, the implicit last entry of every list
 * (OP-03). Which fonts these are is the style module's business.
 */
struct render_chain {
    const struct figfont *const *fonts;
    size_t count;                       /* 0 when none loaded: the default
                                           font is then the current font */
    const struct figfont *default_font; /* never NULL */
};

/* What draws one character. */
struct render_pick {
    int gap;      /* 1 when no font of the chain has the character, so a
                     gap is left (OP-03, step 5) */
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

#endif
