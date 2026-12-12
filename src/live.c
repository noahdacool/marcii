/*
 * live: live mode. See live.h.
 */
#include "live.h"

#include <string.h>

#include "arena.h"

enum live_result live_run(struct term_tty *tty, live_batch_fn batch,
                          void *ctx)
{
    struct arena a;
    char *text = NULL;
    size_t len = 0;
    size_t cap = 0;
    enum live_result result;

    arena_init(&a);
    for (;;) {
        char chunk[4096];
        long got = term_tty_read(tty, chunk, sizeof chunk);

        if (got > 0) {
            size_t n = (size_t)got;

            if (len + n > cap) {
                size_t c = cap == 0 ? 8192 : cap;

                while (len + n > c) {
                    c *= 2;
                }
                text = arena_realloc(&a, text, cap, c);
                cap = c;
            }
            memcpy(text + len, chunk, n);
            len += n;
            continue;
        }
        if (got == TERM_INTERRUPTED) {
            /* OP-40: Ctrl+C exits; what was typed since is dropped. */
            result = LIVE_INTERRUPTED;
            break;
        }
        if (got < 0) {
            result = LIVE_ENDED;
            break;
        }
        /*
         * OP-40, OP-41: Ctrl+D on an empty line submits the batch typed
         * since the last render.
         */
        if (len == 0) {
            /*
             * A terminal that hung up gives the end of input for ever;
             * one that is still there is a terminal yet.
             */
            if (!term_is_tty(tty->fd)) {
                result = LIVE_ENDED;
                break;
            }
            continue;
        }
        /* OP-165: the rendering starts on a line of its own. */
        if (text[len - 1] != '\n') {
            term_tty_write(tty, "\n", 1);
        }
        if (!batch(ctx, text, len)) {
            result = LIVE_STOPPED;
            break;
        }
        /* Each batch is an input of its own, in memory of its own. */
        arena_free(&a);
        text = NULL;
        len = 0;
        cap = 0;
    }
    arena_free(&a);
    return result;
}
