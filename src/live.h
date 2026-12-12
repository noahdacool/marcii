/*
 * live: live mode (SPEC.md § Interactive behavior; § Architecture, Live
 * mode; OP-40, OP-41, OP-165).
 *
 * -e with no text lets the user type (OP-40). Live mode reads the
 * terminal, /dev/tty, through term.c, in the terminal's own mode, so the
 * terminal's line editing works within a line and what the user types
 * stays on screen (OP-41). Ctrl+D renders the batch typed since the last
 * render: on an empty line it submits, and on a line with text in it the
 * terminal needs it pressed twice, the first press ending the line. Each
 * batch becomes a new input (§ Architecture). Ctrl+C ends live mode, and
 * the text typed since the last render is dropped.
 *
 * OP-165: a batch that does not end with a newline leaves the cursor after
 * its text, so live mode writes a newline to the terminal before the batch
 * is rendered, and the rendering starts on a line of its own, below the
 * text.
 */
#ifndef MARCII_LIVE_H
#define MARCII_LIVE_H

#include <stddef.h>

#include "term.h"

/*
 * Renders one batch, text[0 .. len), not NUL-terminated. Returns 1 to go
 * on, or 0 to end live mode, as when the output can no longer be written.
 */
typedef int (*live_batch_fn)(void *ctx, const char *text, size_t len);

/* How live mode ended. */
enum live_result {
    LIVE_INTERRUPTED, /* Ctrl+C */
    LIVE_STOPPED,     /* batch returned 0 */
    LIVE_ENDED        /* the terminal gave no more input, or failed */
};

/*
 * Runs live mode on tty, which has a terminal: reads what the user types
 * and hands each batch to batch, with ctx, until Ctrl+C. An empty batch,
 * Ctrl+D on an empty line with nothing typed since the last render,
 * renders nothing.
 */
enum live_result live_run(struct term_tty *tty, live_batch_fn batch,
                          void *ctx);

#endif
