/*
 * smush: layout modes and smushing rules, and drawing one string in one
 * font (SPEC.md § Fonts; § Architecture, Fonts; OP-04, OP-46, OP-48).
 *
 * A figure is a string drawn in one font: the font's height rows of
 * sub-characters, every row as wide as the figure. Glyphs are added to it
 * one at a time, in the order of the string, and the layout decides how
 * far each new glyph is pushed into the figure (OP-48):
 *
 * - full: the glyph goes beside the figure.
 * - kern: the glyph moves toward the figure until, in some row, a visible
 *   sub-character of one would cover a visible sub-character of the other.
 *   A blank (space) is vacant; a hardblank is visible, though drawn as a
 *   space.
 * - smush: the glyph moves one column further than under kern when, in
 *   every row where the two touch, the two sub-characters merge into one
 *   by the font's smushing rules, or by universal smushing when the font
 *   gives no rules.
 * - default: the font's own layout, from its header. A layout given in a
 *   theme or with -f overrides it for that one font entry (OP-04, OP-46).
 *
 * The algorithm follows FIGlet 2.2.5 (figlet.c: smushem, smushamt and
 * addchar), which is both the reference and the test oracle (SPEC.md
 * § Implementation, OP-44): for every FIGlet font, a string drawn here
 * matches figlet's output byte for byte (tests/figlet_render.sh). These
 * details of FIGlet's are part of that:
 *
 * - full is figlet -W, kern figlet -k, smush figlet -S (the font's rules,
 *   or universal smushing when it has none) and default plain figlet.
 * - The six rules are tried in FIGlet's order: hardblanks (rule 6), equal
 *   characters (1), underscore (2), hierarchy (3), opposite pairs (4) and
 *   big X (5). Universal smushing keeps the later glyph's sub-character,
 *   except that a visible sub-character always wins over a hardblank.
 * - A glyph narrower than two columns never smushes, and nothing smushes
 *   into one: next to such a glyph, smush only kerns.
 * - The edge of the figure counts as something to touch: under kern and
 *   smush, the first glyph moves until its first visible column is the
 *   figure's first column, so the blank columns that start every one of
 *   its rows are dropped, and a glyph that is blank throughout takes no
 *   room at all. A glyph may also move past a narrow or partly blank glyph
 *   and touch the one before it.
 * - A font without Full_Layout takes its layout from Old_Layout as FIGlet
 *   reads it (OP-112).
 *
 * Three choices go beyond FIGlet's fonts:
 *
 * - OP-110: a right-to-left font (Print_Direction 1, such as FIGlet's
 *   ivrit.flf) draws its string from right to left, as FIGlet does: each
 *   new glyph goes to the left of the figure, and everything above holds
 *   with left and right swapped.
 * - OP-111: a glyph whose rows differ in width, which loads silently
 *   (OP-75), is as wide as its widest row; the shorter rows are blank to
 *   their right.
 * - OP-113: the rules compare whole sub-characters, so one beyond ASCII,
 *   which a TOIlet font may have, is never taken for one of the rules'
 *   characters, such as | or \. FIGlet compares only its low byte.
 *
 * Hardblanks stay in a figure's rows, since they stop glyphs while more
 * are added; whoever draws the figure prints them as spaces, as for a
 * glyph (figfont.h). A figure's memory comes from the arena it is given,
 * normally the input's (§ Architecture, design rules).
 *
 *     struct smush_figure fig;
 *
 *     smush_begin(&fig, font, SMUSH_DEFAULT, &arena);
 *     if (smush_add_chars(&fig, chars, n) < n) ...a character is missing
 *     for (r = 0; r < fig.height; r++) ...smush_row(&fig, r), fig.width
 */
#ifndef MARCII_SMUSH_H
#define MARCII_SMUSH_H

#include <stddef.h>
#include <stdint.h>

#include "arena.h"
#include "figfont.h"

/* OP-48: the layout values. */
enum smush_layout {
    SMUSH_DEFAULT = 0, /* the font's own layout: no override (OP-04) */
    SMUSH_FULL,        /* glyphs side by side */
    SMUSH_KERN,        /* pushed together until they touch */
    SMUSH_SMUSH        /* touching edges merge by the font's rules */
};

/*
 * The six horizontal smushing rules (FIGfont standard, "Smushing Rules"),
 * by their code values in the header's Full_Layout.
 */
enum {
    SMUSH_RULE_EQUAL = 1,      /* 1: two equal sub-characters make one */
    SMUSH_RULE_UNDERSCORE = 2, /* 2: _ gives way to | / \ [ ] { } ( ) < > */
    SMUSH_RULE_HIERARCHY = 4,  /* 3: of |, /\, [], {}, () and <>, the
                                  later class wins */
    SMUSH_RULE_PAIR = 8,       /* 4: [] ][ {} }{ () )( make | */
    SMUSH_RULE_BIG_X = 16,     /* 5: /\ makes |, \/ Y, >< X */
    SMUSH_RULE_HARDBLANK = 32  /* 6: two hardblanks make one */
};

/* How a figure lays out its glyphs, for one font and one layout. */
struct smush_mode {
    enum smush_layout layout; /* SMUSH_FULL, SMUSH_KERN or SMUSH_SMUSH,
                                 never SMUSH_DEFAULT */
    unsigned rules;           /* the SMUSH_RULE_* bits smush applies; 0
                                 means universal smushing */
    int right_to_left;        /* 1 for a right-to-left font (OP-110) */
};

/*
 * The mode layout gives font f: the layout itself, or the font's own for
 * SMUSH_DEFAULT (OP-04, OP-48), with the font's smushing rules and its
 * print direction.
 */
struct smush_mode smush_mode(const struct figfont *f,
                             enum smush_layout layout);

/*
 * OP-111: the width of glyph g of font f, its widest row. A glyph narrower
 * than two columns never smushes (see above).
 */
size_t smush_glyph_width(const struct figfont *f,
                         const struct figfont_glyph *g);

/*
 * A figure. Its fields are read-only for users of the module; those after
 * width are the module's own.
 */
struct smush_figure {
    const struct figfont *font;
    struct smush_mode mode;
    int height;        /* rows: the font's height */
    size_t width;      /* columns in every row */

    struct arena *arena;
    uint32_t *cells;   /* height rows of cap cells, row after row */
    size_t cap;        /* cells in each row */
    size_t start;      /* where the figure's first column is in a row */
    uint32_t *tags;    /* for each cell, the tag of the glyph that put its
                          sub-character there (smush_add_tagged) */
    size_t *edges;     /* for each row, where its visible part ends: one
                          past its last visible sub-character (0 when it
                          has none), or in a right-to-left figure its
                          first one (width when it has none) */
    size_t last_width; /* the width of the glyph added last; 0 at first */
};

/*
 * Starts an empty figure, width 0, in font f with layout. Its memory comes
 * from a; f must outlive it.
 */
void smush_begin(struct smush_figure *fig, const struct figfont *f,
                 enum smush_layout layout, struct arena *a);

/* Adds glyph g, one of the figure's font's, after the glyphs added so far. */
void smush_add(struct smush_figure *fig, const struct figfont_glyph *g);

/*
 * Adds glyph g as smush_add does, and tags the cells it draws with tag, so
 * that whoever draws the figure knows which glyph each cell shows: a
 * layout colors each character's cells with its style, and finds where one
 * word ends and the next begins. A cell takes the tag of the glyph whose
 * sub-character it shows; where two smush into a new one, such as | from
 * [ and ], the later glyph's. smush_add tags its cells 0.
 */
void smush_add_tagged(struct smush_figure *fig, const struct figfont_glyph *g,
                      uint32_t tag);

/*
 * Adds the glyphs for the n characters in chars, in order, stopping at the
 * first one the font has no glyph for. Returns how many were added: n when
 * the font has them all. Choosing another font or a gap for a missing
 * character is the caller's business (OP-03).
 */
size_t smush_add_chars(struct smush_figure *fig, const uint32_t *chars,
                       size_t n);

/*
 * Row r of the figure, top first: fig->width sub-characters, hardblanks
 * included. Valid until the next glyph is added.
 */
const uint32_t *smush_row(const struct smush_figure *fig, int r);

/* The tags of row r's cells, as smush_row gives the cells. */
const uint32_t *smush_tags(const struct smush_figure *fig, int r);

#endif
