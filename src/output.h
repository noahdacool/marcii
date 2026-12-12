/*
 * output: rows of cells to bytes (SPEC.md § Color and output;
 * § Architecture, Output; OP-10, OP-31, OP-32, OP-35, OP-144, OP-150,
 * OP-154, OP-155).
 *
 * Output is the one module that writes rendered bytes and escape codes
 * (§ Architecture, design rules): the layout hands it rows of cells
 * through a layout_sink, and it writes each row to two places.
 *
 * - The terminal, standard output, gets every row: output always goes
 *   there (Settled), in color when color is on (OP-32). Each cell's
 *   style gives its colors and attributes, as SGR escape codes, and a row
 *   ends with the codes reset, so no color reaches past it or into a gap.
 * - The -o file, when one is given, gets the same rows, never in color
 *   (OP-31). It is overwritten, and the rows of every input go into it as
 *   one stream, so it holds what the terminal shows, the gaps between
 *   input files included (OP-35).
 *
 * A row in plain text is each cell's character, then the marks attached
 * to it (OP-144), then a newline, with the blanks that end the row left
 * out. The second column of a wide character prints nothing. In color, a
 * blank that shows a color, through a background or the reverse or
 * underline attribute, counts as a cell that shows, so a background fills
 * every glyph's box to its end (OP-155).
 *
 * Colors are written in the form the terminal shows (OP-10): a named
 * color as one of the 16 ANSI colors, at every depth; a 256-color index
 * as one when the terminal shows 256 colors or more; #RRGGBB as 24-bit
 * color when it shows that. A color the terminal cannot show becomes the
 * nearest one it can (OP-150): see output_downgrade.
 *
 * The pause prompt arrives with M11 (PLAN.md); until then a pause prints
 * nothing, as for output that is not a terminal (OP-24).
 */
#ifndef MARCII_OUTPUT_H
#define MARCII_OUTPUT_H

#include <stddef.h>
#include <stdio.h>

#include "layout.h"
#include "term.h"
#include "theme.h"

/* One place rows go. */
struct output_stream {
    FILE *fp;         /* NULL when not in use */
    const char *name; /* the -o file's name; NULL for standard output */
    int color;        /* rows go in color */
    int failed;       /* a write failed: reported once, and nothing more
                         is written */
};

/* The output of one run. The members are the module's own. */
struct output {
    struct output_stream term; /* standard output */
    struct output_stream file; /* the -o file */
    enum term_depth depth;     /* the colors the terminal shows */
};

/*
 * Starts writing rows to fp, standard output: in color when color is 1,
 * in the colors that depth allows. No -o file is open yet.
 */
void output_open(struct output *o, FILE *fp, int color,
                 enum term_depth depth);

/*
 * -o (OP-31, OP-154): opens the file path for writing, emptying it, so
 * that every row from now on goes there too, without color. inputs[0 ..
 * ninputs) are the run's input files, "-" being standard input: a regular
 * file that is one of them is left alone, since emptying it would destroy
 * an input before it is read. Returns 1, or 0 after an error, which is
 * reported as a runtime error (exit code 1); the run should then stop
 * before rendering anything.
 */
int output_file(struct output *o, const char *path,
                const char *const *inputs, size_t ninputs);

/* The sink that feeds o, for layout_open. o must outlive the layout. */
void output_sink(struct output *o, struct layout_sink *sink);

/*
 * Whether every place o writes to has failed, so that rendering may stop.
 * A failure is reported once, when it happens, as a runtime error.
 */
int output_failed(const struct output *o);

/*
 * Flushes standard output and closes the -o file. Returns 1, or 0 when a
 * write failed, which is reported as a runtime error (exit code 1).
 */
int output_close(struct output *o);

/*
 * OP-10, OP-150: color c in a form a terminal of the given depth shows.
 * A named color, or no color, stays as it is. Otherwise the color becomes
 * the nearest one the terminal shows, by the squared distance between
 * their red, green and blue values: an index from 16 to 255 for 256
 * colors, and a named color for 16, an index from 0 to 15 being the named
 * color with its number. The 16 named colors are taken to look as they do
 * in xterm, and indexes 16 to 255 as xterm draws them.
 */
struct theme_color output_downgrade(struct theme_color c,
                                    enum term_depth depth);

#endif
