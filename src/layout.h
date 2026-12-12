/*
 * layout: blocks to rows of cells (SPEC.md § Rendering and layout;
 * § Wrapping; § Directives, align; § Architecture, Layout; OP-17 to OP-21,
 * OP-25 to OP-30, OP-56, OP-59, OP-63, OP-140 to OP-144).
 *
 * The layout takes the blocks of each input one at a time, as the parser
 * gives them, draws their text through render.c, and hands the rows it makes
 * to a sink, which output.c provides: the layout never writes a byte
 * (§ Architecture, design rules). It keeps only the line it is drawing.
 *
 * Horizontally (OP-17, OP-102, OP-140, OP-142):
 *
 * - Every source line is a line of its own (OP-20), shifted right by
 *   indent.columns for each of its indent levels. A list item's marker is
 *   drawn at the item's indentation, followed by a space in the marker's
 *   font; the item's text starts right after it, at the item's content
 *   column, where its other lines, the pieces of its wrapped lines and the
 *   blocks nested in it line up too.
 * - A line wider than the width wraps (§ Wrapping): under word, between
 *   words, a word too wide for any line breaking between characters with a
 *   hyphen (OP-29); under char, between characters; chop cuts each line at
 *   the width, and with word or char keeps only the first piece of each
 *   line; none leaves lines as they are. Spaces where a line wraps are
 *   dropped.
 * - Each piece is aligned within its box, from its indentation to the width
 *   (OP-27): leading, trailing, hcenter, or justify, which spreads a piece
 *   across its box by sharing the spare columns among its word gaps, except
 *   the last piece of each line (OP-142). A list item's marker goes with its
 *   first line. With no width limit, every line is leading (OP-63).
 *
 * Vertically (OP-20, OP-26, OP-59, OP-141): lines separated by a newline
 * are spacing.line blank lines apart, lines with a blank line between them
 * spacing.paragraph, and the pieces of one wrapped line spacing.wrapped. A
 * block's style adds its pad_above before its first line and its pad_below
 * after its last; the gap is floored at zero. A new input starts as if a
 * blank line came before it (OP-35).
 *
 * Fonts of one line sit on one baseline (OP-25); see render.h.
 */
#ifndef MARCII_LAYOUT_H
#define MARCII_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#include "arena.h"
#include "config.h"
#include "markdown.h"
#include "render.h"
#include "style.h"

/*
 * One column of one row of output (§ Architecture, key data structures:
 * Cell).
 */
struct layout_cell {
    uint32_t ch;               /* the character: ' ' when blank, or
                                  RENDER_TAIL for the second column of a
                                  wide character, which prints nothing */
    const char *marks;         /* NULL, or characters of no width printed
                                  after ch, in UTF-8 (OP-144) */
    const struct style *style; /* the style whose colors the cell takes;
                                  NULL for none */
};

/* One row of cells, cells[0 .. n). */
struct layout_row {
    const struct layout_cell *cells;
    size_t n;
};

/* Where rows go: output.c, or a test. */
struct layout_sink {
    void *ctx;
    /* One row of output, cells[0 .. n); n is 0 for a blank line. */
    void (*row)(void *ctx, const struct layout_cell *cells, size_t n);
    /*
     * A pause directive between two rows (OP-24), with its prompt,
     * lines[0 .. nlines), one row for each line of the prompt; nlines is 0
     * for a pause with no prompt. The prompt is printed as raw characters
     * rather than in an ASCII font: drawn as the pseudo-font none draws
     * text (OP-144), with a tab advancing to the next multiple of 4
     * columns (OP-143), in no style, and every cell kept, the blanks that
     * end a line included, since they place the cursor (OP-164).
     */
    void (*pause)(void *ctx, const struct layout_row *lines, size_t nlines);
};

struct layout_options {
    int width;                /* columns, or 0 for no limit (OP-30) */
    unsigned wrap;            /* CONFIG_WRAP_* modes, as config_parse_wrap
                                 gives them; never 0 */
    int indent_columns;       /* indent.columns (OP-17) */
    enum config_align align;  /* the config's alignment, with which every
                                 input starts (OP-27, OP-63) */
};

/* A marker waiting for the line it is drawn on (OP-140). */
struct layout_marker {
    struct render_tile tile;
    long x;
    const struct style *style;
};

/* The layout of one run. The members are the module's own. */
struct layout {
    struct styles *styles;
    struct layout_options opt;
    struct layout_sink sink;
    struct style_spacing spacing;
    enum config_align align;   /* the alignment now (OP-27) */

    int any_line;              /* a line has been drawn in this run */
    int input_start;           /* the next line is an input's first */
    int pad_below;             /* the pad_below of the block drawn last */

    long *content;             /* content[d]: the content column of the
                                  open list item at depth d (OP-140) */
    size_t ncontent;
    size_t cap_content;

    /*
     * Items whose first line is another block's, such as "- # Title"
     * (OP-140): their markers wait for that line.
     */
    int waiting;               /* an item waits for its first line */
    int wait_depth;            /* the depth of the innermost such item */
    int wait_gap;              /* the gap before its line: the first
                                  item's */
    struct layout_marker *pending;
    size_t npending;
    size_t cap_pending;

    struct arena keep;         /* the content columns */
    struct arena block;        /* the block being drawn: its lines'
                                  characters and pieces */
    struct arena piece;        /* the piece of a line being drawn */
    struct arena scratch;      /* what measures a piece while wrapping */
    struct arena marks;        /* the markers that wait */
};

/*
 * Starts a run's layout: s gives the styles and the spacing, opt the width,
 * wrapping, indentation and alignment, and rows go to sink. s must outlive
 * l. Free l with layout_close.
 */
void layout_open(struct layout *l, struct styles *s,
                 const struct layout_options *opt,
                 const struct layout_sink *sink);

/*
 * An input starts: its alignment is the config's (OP-63), and its first
 * line comes a blank line's gap after the last input's (OP-35).
 */
void layout_input(struct layout *l);

/* Lays out block b, one of the current input's, in order. */
void layout_block(struct layout *l, const struct md_block *b);

/* The current input ends: a marker still waiting is drawn on its own. */
void layout_input_end(struct layout *l);

void layout_close(struct layout *l);

#endif
