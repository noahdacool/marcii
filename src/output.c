/*
 * output: rows of cells to bytes. See output.h.
 */
#include "output.h"

#include <errno.h>
#include <string.h>

#include "diag.h"
#include "utf8.h"

void output_open(struct output *o, FILE *fp)
{
    o->fp = fp;
    o->failed = 0;
}

/* A failed write is a runtime error, reported once (OP-43). */
static void fail(struct output *o)
{
    if (!o->failed) {
        o->failed = 1;
        diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(errno));
    }
}

static void put(struct output *o, const char *s, size_t n)
{
    if (o->failed || n == 0) {
        return;
    }
    if (fwrite(s, 1, n, o->fp) != n) {
        fail(o);
    }
}

/* A cell that shows nothing: a space with no marks on it. */
static int blank(const struct layout_cell *c)
{
    return c->ch == ' ' && c->marks == NULL;
}

static void on_row(void *ctx, const struct layout_cell *cells, size_t n)
{
    struct output *o = ctx;
    size_t i;

    /* OP-144: a row of plain text ends at its last cell that shows. */
    while (n > 0 && blank(&cells[n - 1])) {
        n--;
    }
    for (i = 0; i < n; i++) {
        char buf[UTF8_MAX];

        /* The second column of a wide character prints nothing. */
        if (cells[i].ch != RENDER_TAIL) {
            put(o, buf, utf8_encode(cells[i].ch, buf));
        }
        if (cells[i].marks != NULL) {
            put(o, cells[i].marks, strlen(cells[i].marks));
        }
    }
    put(o, "\n", 1);
}

/* Until M11 builds the pause prompt (OP-24), a pause prints nothing. */
static void on_pause(void *ctx, const char *prompt, size_t len)
{
    (void)ctx;
    (void)prompt;
    (void)len;
}

void output_sink(struct output *o, struct layout_sink *sink)
{
    sink->ctx = o;
    sink->row = on_row;
    sink->pause = on_pause;
}

int output_close(struct output *o)
{
    if (!o->failed && fflush(o->fp) != 0) {
        fail(o);
    }
    return !o->failed;
}
