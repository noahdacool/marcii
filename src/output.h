/*
 * output: rows of cells to bytes (SPEC.md § Color and output;
 * § Architecture, Output).
 *
 * Output is the one module that writes rendered bytes (§ Architecture,
 * design rules): the layout hands it rows of cells through a layout_sink,
 * and it turns them into text.
 *
 * So far it writes plain text to one stream, as golden tests and piped
 * output read it: each cell's character, then the marks attached to it
 * (OP-144), with the blank cells that end a row left out, and a newline.
 * The second column of a wide character prints nothing. Colors, the -o
 * file and the terminal arrive with M10, and the pause prompt with M11
 * (PLAN.md); until then a pause directive prints nothing.
 */
#ifndef MARCII_OUTPUT_H
#define MARCII_OUTPUT_H

#include <stdio.h>

#include "layout.h"

struct output {
    FILE *fp;
    int failed; /* a write failed: reported once, and nothing more is
                   written */
};

/* Starts writing plain text to fp. */
void output_open(struct output *o, FILE *fp);

/* The sink that feeds o, for layout_open. o must outlive the layout. */
void output_sink(struct output *o, struct layout_sink *sink);

/*
 * Flushes what o wrote. Returns 1, or 0 when a write failed, which is
 * reported as a runtime error (exit code 1).
 */
int output_close(struct output *o);

#endif
