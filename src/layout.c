/*
 * layout: blocks to rows of cells. See layout.h.
 */
#include "layout.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "diag.h"
#include "utf8.h"

/* The characters of a line, each with the style its cells take. */
struct line_chars {
    struct render_char *rc;
    const struct style **style;
    size_t n;
    size_t cap;
};

/* A piece of a line: the characters [start, end), plus a hyphen. */
struct piece {
    size_t start;
    size_t end;
    int hyphen; /* OP-29: a word broken here ends in a hyphen */
    int more;   /* the line goes on after it (OP-142: justify) */
};

/* A tile placed on a line, its left column at x. */
struct placed {
    const struct render_tile *tile;
    long x;
    const struct style *style;         /* every cell's, when styles is
                                          NULL */
    const struct style *const *styles; /* by the owner of each cell */
};

/* ------------------------------------------------------------------ */
/* Small helpers.                                                       */

static int is_space(const struct render_char *c)
{
    return c->c == ' ';
}

static int floor0(long n)
{
    if (n < 0) {
        return 0;
    }
    return n > INT_MAX ? INT_MAX : (int)n;
}

static long add_clamped(long a, long b)
{
    if (b > 0 && a > LONG_MAX - b) {
        return LONG_MAX;
    }
    return a + b;
}

/* OP-17: each indent level shifts a line right by indent.columns. */
static long indent_x(const struct layout *l, int levels)
{
    long cols = l->opt.indent_columns;

    if (levels <= 0 || cols <= 0) {
        return 0;
    }
    if ((long)levels > LONG_MAX / cols) {
        return LONG_MAX;
    }
    return (long)levels * cols;
}

/*
 * OP-143: a line's box starts at most one column before the width, so a
 * line indented past the width still has a column to draw in.
 */
static long clamp_x(const struct layout *l, long x)
{
    if (l->opt.width > 0 && x > l->opt.width - 1) {
        return l->opt.width - 1;
    }
    return x;
}

/* The content column of the list item at depth, or 0 (OP-140). */
static long content_at(const struct layout *l, int depth)
{
    size_t d;

    if (depth < 0 || l->ncontent == 0) {
        return 0;
    }
    d = (size_t)depth;
    return l->content[d < l->ncontent ? d : l->ncontent - 1];
}

/*
 * Where the lines of a block at depth start, before their own indentation:
 * the content column of the item the block is in (OP-102, OP-140).
 */
static long base_x(const struct layout *l, int depth)
{
    return depth > 0 ? content_at(l, depth - 1) : 0;
}

static void set_content(struct layout *l, int depth, long x)
{
    size_t d = depth > 0 ? (size_t)depth : 0;

    if (d >= l->cap_content) {
        size_t cap = l->cap_content == 0 ? 8 : l->cap_content;

        while (cap <= d) {
            cap *= 2;
        }
        l->content = arena_realloc(&l->keep, l->content,
                                   l->cap_content * sizeof *l->content,
                                   cap * sizeof *l->content);
        l->cap_content = cap;
    }
    while (l->ncontent < d) {
        l->content[l->ncontent] = l->ncontent > 0
                                      ? l->content[l->ncontent - 1]
                                      : 0;
        l->ncontent++;
    }
    l->content[d] = x;
    l->ncontent = d + 1;
}

static void push_char(struct layout *l, struct line_chars *lc, uint32_t c,
                      const char *bytes, size_t nbytes,
                      const struct style *st)
{
    if (lc->n == lc->cap) {
        size_t cap = lc->cap == 0 ? 64 : lc->cap * 2;

        lc->rc = arena_realloc(&l->block, lc->rc, lc->cap * sizeof *lc->rc,
                               cap * sizeof *lc->rc);
        lc->style = arena_realloc(&l->block, lc->style,
                                  lc->cap * sizeof *lc->style,
                                  cap * sizeof *lc->style);
        lc->cap = cap;
    }
    lc->rc[lc->n].c = c;
    lc->rc[lc->n].bytes = bytes;
    lc->rc[lc->n].nbytes = nbytes;
    lc->rc[lc->n].chain = &st->chain;
    lc->style[lc->n] = st;
    lc->n++;
}

/*
 * Appends the UTF-8 text s[0..len), every character of it in style st.
 * OP-143: a tab inside a line advances to the next multiple of 4
 * characters, as a tab in the indentation does (OP-17), counting from the
 * start of the line's text in *col.
 */
static void push_text(struct layout *l, struct line_chars *lc, const char *s,
                      size_t len, const struct style *st, size_t *col)
{
    size_t i = 0;

    while (i < len) {
        size_t n;
        uint32_t c = utf8_decode(s + i, len - i, &n);

        if (c == '\t') {
            do {
                push_char(l, lc, ' ', NULL, 0, st);
                (*col)++;
            } while (*col % 4 != 0);
        } else {
            push_char(l, lc, c, s + i, n, st);
            (*col)++;
        }
        i += n;
    }
}

/* The characters of a line of block b, each in its run's style. */
static void line_chars(struct layout *l, const struct md_block *b,
                       const struct md_line *line, struct line_chars *lc)
{
    size_t col = 0;
    size_t i;

    memset(lc, 0, sizeof *lc);
    for (i = 0; i < line->nruns; i++) {
        const struct md_run *r = &line->runs[i];

        push_text(l, lc, r->text, r->len, style_run(l->styles, b, r), &col);
    }
}

/*
 * The font of a style that draws a space: what an empty line of the style
 * is as tall as (OP-141). NULL for none, one row.
 */
static const struct figfont *first_font(const struct style *st)
{
    return st->chain.count > 0 ? st->chain.fonts[0].font
                               : st->chain.default_font.font;
}

/* ------------------------------------------------------------------ */
/* Rows.                                                                */

/* gap blank lines; none before the run's first line (OP-141). */
static void gap_before(struct layout *l, int gap)
{
    int i;

    if (!l->any_line) {
        return;
    }
    for (i = 0; i < gap; i++) {
        l->sink.row(l->sink.ctx, NULL, 0);
    }
}

/*
 * Whether rows are cut at the width: under every mode but none (§ Wrapping:
 * chop; OP-29: a character wider than the line).
 */
static int cuts(const struct layout *l)
{
    return l->opt.width > 0 && !(l->opt.wrap & CONFIG_WRAP_NONE);
}

/*
 * Draws tiles[0..n), each moved right by shift, as rows: one line of
 * output, every tile on its baseline (OP-25).
 */
static void emit(struct layout *l, const struct placed *tiles, size_t n,
                 long shift)
{
    int ascent = 0;
    int descent = 0;
    size_t width = 0;
    struct layout_cell *row;
    size_t i;
    int r;

    for (i = 0; i < n; i++) {
        const struct render_tile *t = tiles[i].tile;
        long end = add_clamped(add_clamped(tiles[i].x, shift),
                               (long)t->width);

        if (t->baseline > ascent) {
            ascent = t->baseline;
        }
        if (t->height - t->baseline > descent) {
            descent = t->height - t->baseline;
        }
        if (end > 0 && (size_t)end > width) {
            width = (size_t)end;
        }
    }
    if (cuts(l) && width > (size_t)l->opt.width) {
        width = (size_t)l->opt.width;
    }
    row = arena_calloc(&l->piece, width > 0 ? width : 1, sizeof *row);
    for (r = 0; r < ascent + descent; r++) {
        int cut_tail = 0;
        size_t c;

        for (c = 0; c < width; c++) {
            row[c].ch = ' ';
            row[c].marks = NULL;
            row[c].style = NULL;
        }
        for (i = 0; i < n; i++) {
            const struct render_tile *t = tiles[i].tile;
            int tr = r - (ascent - t->baseline);
            long x = tiles[i].x + shift;

            if (tr < 0 || tr >= t->height) {
                continue;
            }
            for (c = 0; c < t->width; c++) {
                const struct render_cell *cell = render_cell_at(t, tr, c);
                long at = x + (long)c;
                struct layout_cell *out;

                if (at < 0) {
                    continue;
                }
                if ((size_t)at >= width) {
                    if ((size_t)at == width && cell->ch == RENDER_TAIL) {
                        cut_tail = 1;
                    }
                    continue;
                }
                out = &row[at];
                out->ch = cell->ch;
                out->marks = cell->marks;
                if (tiles[i].styles == NULL) {
                    out->style = tiles[i].style;
                } else {
                    out->style = cell->owner >= 0
                                     ? tiles[i].styles[cell->owner]
                                     : NULL;
                }
            }
        }
        /* A wide character cut in half at the width shows as a space. */
        if (cut_tail && width > 0) {
            row[width - 1].ch = ' ';
            row[width - 1].marks = NULL;
        }
        l->sink.row(l->sink.ctx, row, width);
    }
    l->any_line = 1;
    l->input_start = 0;
}

/* ------------------------------------------------------------------ */
/* Wrapping (§ Wrapping; OP-28, OP-29, OP-143).                         */

static void push_piece(struct layout *l, struct piece **out, size_t *n,
                       size_t *cap, size_t start, size_t end, int hyphen)
{
    if (*n == *cap) {
        size_t c = *cap == 0 ? 4 : *cap * 2;

        *out = arena_realloc(&l->block, *out, *cap * sizeof **out,
                             c * sizeof **out);
        *cap = c;
    }
    (*out)[*n].start = start;
    (*out)[*n].end = end;
    (*out)[*n].hyphen = hyphen;
    (*out)[*n].more = 1;
    (*n)++;
}

/* end, less the spaces that end chars[start..end) (OP-143). */
static size_t trim_end(const struct line_chars *lc, size_t start, size_t end)
{
    while (end > start && is_space(&lc->rc[end - 1])) {
        end--;
    }
    return end;
}

/*
 * OP-29: under word, the word chars[i..k), too wide for a line of avail
 * columns even on its own, breaks between characters with a hyphen after
 * each piece but its last; chars[start..i) are spaces before it. Returns
 * where the first piece ends, one character in at least, and in *hyphen
 * whether a hyphen follows it: OP-143 leaves the hyphen out when not even
 * one character fits with it. The hyphen is drawn in the style of the
 * character before it, and measured with the piece, since it may smush
 * into it.
 */
static size_t break_word(struct layout *l, const struct line_chars *lc,
                         size_t start, size_t i, size_t k, size_t avail,
                         int *hyphen)
{
    size_t best = 0;
    size_t t;

    for (t = i; t < k; t++) {
        struct render_line rl;
        struct render_char h = lc->rc[t];
        size_t u;

        render_line_begin(&rl, &l->scratch);
        for (u = start; u <= t; u++) {
            render_line_add(&rl, &lc->rc[u], (long)u);
        }
        h.c = '-';
        h.bytes = NULL;
        h.nbytes = 0;
        render_line_add(&rl, &h, (long)t);
        if (render_line_width(&rl) > avail) {
            break;
        }
        best = t + 1;
    }
    if (best > i) {
        *hyphen = 1;
        return best;
    }
    *hyphen = 0;
    return i + 1;
}

/*
 * Wraps chars[0..n) into pieces of at most avail columns, avail 0 for no
 * limit, as the wrap modes say (§ Wrapping). Returns the number of pieces,
 * one at least.
 */
static size_t wrap(struct layout *l, const struct line_chars *lc,
                   size_t avail, struct piece **out)
{
    unsigned modes = l->opt.wrap;
    int by_char = (modes & CONFIG_WRAP_CHAR) != 0;
    size_t n = lc->n;
    size_t count = 0;
    size_t cap = 0;
    size_t pos = 0;

    *out = NULL;
    /*
     * With no limit, under none, or under chop alone, a line is one piece;
     * chop cuts it at the width as it is drawn.
     */
    if (avail == 0 || !(modes & (CONFIG_WRAP_WORD | CONFIG_WRAP_CHAR))) {
        push_piece(l, out, &count, &cap, 0, trim_end(lc, 0, n), 0);
        (*out)[0].more = 0;
        return count;
    }
    while (pos < n) {
        struct render_line rl;
        size_t start;
        size_t end;
        size_t i;
        int hyphen = 0;

        /* OP-143: spaces where a line wraps are dropped. */
        if (count > 0) {
            while (pos < n && is_space(&lc->rc[pos])) {
                pos++;
            }
            if (pos == n) {
                break;
            }
        }
        start = pos;
        end = pos;
        i = pos;
        render_line_begin(&rl, &l->scratch);
        while (i < n) {
            size_t j = i;
            size_t t;
            int over = 0;

            /* The next chunk: spaces, then a word, or one character. */
            while (j < n && is_space(&lc->rc[j])) {
                j++;
            }
            if (j == n) {
                break; /* only spaces are left, and they end the line */
            }
            /*
             * Its characters, one at a time, until it ends or the piece is
             * wider than the line. Then the rest cannot fit either, since
             * a character never makes a line narrower, so a very long word
             * is read only as far as the line reaches.
             */
            for (t = i; t < n; t++) {
                if (t > j && (by_char || is_space(&lc->rc[t]))) {
                    break;
                }
                render_line_add(&rl, &lc->rc[t], (long)t);
                if (render_line_width(&rl) > avail) {
                    over = 1;
                    break;
                }
            }
            if (!over) {
                end = t;
                i = t;
                continue;
            }
            if (end == start) {
                /*
                 * The chunk does not fit even alone. OP-29: under word, a
                 * word breaks between characters, with a hyphen; under
                 * char, and for a single character under word, a character
                 * wider than the line is chopped where the line ends.
                 */
                end = by_char ? j + 1
                              : break_word(l, lc, start, j, t + 1, avail,
                                           &hyphen);
            }
            break;
        }
        if (end == start) {
            break; /* nothing but spaces */
        }
        pos = end;
        push_piece(l, out, &count, &cap, start, trim_end(lc, start, end),
                   hyphen);
        /* The piece is found: what measured it is not needed again. */
        arena_free(&l->scratch);
        /*
         * § Wrapping: chop with word or char truncates the line where the
         * wrap would otherwise occur, so only the first piece is kept; a
         * word broken there takes no hyphen, since nothing follows it
         * (OP-143).
         */
        if (modes & CONFIG_WRAP_CHOP) {
            (*out)[0].hyphen = 0;
            (*out)[0].more = trim_end(lc, pos, n) > pos;
            return 1;
        }
    }
    arena_free(&l->scratch);
    if (count == 0) {
        push_piece(l, out, &count, &cap, 0, 0, 0);
    }
    (*out)[count - 1].more = 0;
    return count;
}

/* ------------------------------------------------------------------ */
/* Justify (OP-27, OP-142).                                             */

/* A gap between two words of a piece: the spaces chars[gs..ge). */
struct gap {
    size_t gs;
    size_t ge;
    long *cuts;   /* for each row, the column the extra columns go
                     before */
    long order;   /* where it is, for sorting the gaps left to right */
    size_t extra; /* the columns it gains */
};

static int visible(const struct render_cell *c)
{
    return c->ch != ' ' || c->marks != NULL;
}

/*
 * The column, in each row, between the cells of the characters before gap
 * g and those after it: the ones before on the left, or on the right when
 * rtl, as in a right-to-left font (OP-110). Returns 0 when some row has no
 * such column, because a glyph reaches across the space; the gap then
 * cannot widen without tearing that glyph.
 */
static int find_cuts(const struct render_tile *t, struct gap *g, int rtl)
{
    long fallback = -1;
    int r;

    for (r = 0; r < t->height; r++) {
        long left = -1;              /* the last visible cell on the left */
        long right = (long)t->width; /* the first one on the right */
        size_t c;

        for (c = 0; c < t->width; c++) {
            const struct render_cell *cell = render_cell_at(t, r, c);
            size_t owner;
            int before;

            if (!visible(cell) || cell->owner < 0) {
                continue;
            }
            owner = (size_t)cell->owner;
            if (owner >= g->gs && owner < g->ge) {
                continue;
            }
            before = owner < g->gs;
            if (before != rtl) {
                left = (long)c;
            } else if (right == (long)t->width) {
                right = (long)c;
            }
        }
        if (left >= 0 && right < (long)t->width && left >= right) {
            return 0;
        }
        g->cuts[r] = left >= 0 ? left + 1
                               : (right < (long)t->width ? right : -1);
        if (g->cuts[r] > fallback) {
            fallback = g->cuts[r];
        }
    }
    /* A row with nothing on either side widens anywhere alike. */
    if (fallback < 0) {
        fallback = 0;
    }
    for (r = 0; r < t->height; r++) {
        if (g->cuts[r] < 0) {
            g->cuts[r] = fallback;
        }
    }
    g->order = fallback;
    return 1;
}

static void blank_cells(struct render_cell *out, size_t *at, size_t n,
                        long owner)
{
    size_t i;

    for (i = 0; i < n; i++) {
        out[*at].ch = ' ';
        out[*at].marks = NULL;
        out[*at].owner = owner;
        (*at)++;
    }
}

/*
 * OP-27, OP-142: justify spreads the piece t, drawn from chars[0..n), to
 * width columns, sharing the spare ones among its word gaps, the first
 * gaps from the left taking one more. A piece with no gap that can widen
 * keeps its width.
 */
static void justify(struct layout *l, const struct render_char *chars,
                    size_t n, struct render_tile *t, size_t width)
{
    struct gap *gaps;
    struct render_cell *cells;
    size_t ngaps = 0;
    size_t spare;
    size_t i;
    int r;

    if (t->width >= width || n == 0) {
        return;
    }
    spare = width - t->width;
    gaps = arena_calloc(&l->piece, n, sizeof *gaps);
    for (i = 1; i < n; i++) {
        size_t j = i;
        struct gap *g;

        if (!is_space(&chars[i]) || is_space(&chars[i - 1])) {
            continue;
        }
        while (j < n && is_space(&chars[j])) {
            j++;
        }
        if (j == n) {
            break;
        }
        g = &gaps[ngaps];
        g->gs = i;
        g->ge = j;
        g->cuts = arena_calloc(&l->piece, (size_t)t->height,
                               sizeof *g->cuts);
        if (find_cuts(t, g, 0) || find_cuts(t, g, 1)) {
            ngaps++;
        }
    }
    if (ngaps == 0) {
        return;
    }
    for (i = 1; i < ngaps; i++) {
        struct gap g = gaps[i];
        size_t j = i;

        while (j > 0 && gaps[j - 1].order > g.order) {
            gaps[j] = gaps[j - 1];
            j--;
        }
        gaps[j] = g;
    }
    for (i = 0; i < ngaps; i++) {
        gaps[i].extra = spare / ngaps + (i < spare % ngaps ? 1 : 0);
    }
    cells = arena_calloc(&l->piece, (size_t)t->height * width,
                         sizeof *cells);
    for (r = 0; r < t->height; r++) {
        struct render_cell *out = cells + (size_t)r * width;
        long floor_cut = 0;
        size_t at = 0;
        size_t gi = 0;
        size_t c;

        for (c = 0; c < t->width; c++) {
            while (gi < ngaps) {
                long cut = gaps[gi].cuts[r];

                if (cut < floor_cut) {
                    cut = floor_cut;
                }
                if ((size_t)cut > c) {
                    break;
                }
                floor_cut = cut;
                blank_cells(out, &at, gaps[gi].extra, (long)gaps[gi].gs);
                gi++;
            }
            out[at++] = *render_cell_at(t, r, c);
        }
        for (; gi < ngaps; gi++) {
            blank_cells(out, &at, gaps[gi].extra, (long)gaps[gi].gs);
        }
    }
    t->cells = cells;
    t->width = width;
}

/* ------------------------------------------------------------------ */
/* Lines.                                                               */

/*
 * How far a line from left to right moves right in its box, which ends at
 * the width (OP-27, OP-142).
 */
static long align_shift(const struct layout *l, long left, long right)
{
    long room;

    /* OP-63: with no width limit, alignment is always leading. */
    if (l->opt.width <= 0) {
        return 0;
    }
    room = (long)l->opt.width - right;
    if (room <= 0 || right < left) {
        return 0;
    }
    switch (l->align) {
    case CONFIG_ALIGN_TRAILING:
        return room;
    case CONFIG_ALIGN_HCENTER:
        return room / 2;
    case CONFIG_ALIGN_LEADING:
    case CONFIG_ALIGN_JUSTIFY:
        break;
    }
    return 0;
}

/*
 * Lays out one source line, lc, in a box from x to the width: wraps it,
 * aligns each piece and draws it. pre are tiles drawn left of its first
 * piece: list markers (OP-140); the line's alignment moves them with it.
 * gap is the gap before the first piece; the others come spacing.wrapped
 * apart. empty is the font an empty line is as tall as.
 */
static void layout_line(struct layout *l, const struct line_chars *lc,
                        long x, const struct placed *pre, size_t npre,
                        int gap, const struct figfont *empty)
{
    struct piece *pieces;
    size_t avail = 0;
    size_t count;
    size_t k;

    x = clamp_x(l, x);
    if (l->opt.width > 0) {
        avail = (size_t)(l->opt.width - x);
    }
    count = wrap(l, lc, avail, &pieces);
    for (k = 0; k < count; k++) {
        const struct piece *p = &pieces[k];
        size_t n = p->end - p->start;
        size_t nfirst = k == 0 ? npre : 0;
        struct render_char *chars;
        const struct style **styles;
        struct render_tile tile;
        struct placed *tiles;
        size_t ntiles = 0;
        long left = x;
        long shift = 0;
        size_t i;

        chars = arena_calloc(&l->piece, n + 1, sizeof *chars);
        styles = arena_calloc(&l->piece, n + 1, sizeof *styles);
        for (i = 0; i < n; i++) {
            chars[i] = lc->rc[p->start + i];
            styles[i] = lc->style[p->start + i];
        }
        if (p->hyphen && n > 0) {
            /* OP-29, OP-143: in the style of the character before it. */
            chars[n] = chars[n - 1];
            chars[n].c = '-';
            chars[n].bytes = NULL;
            chars[n].nbytes = 0;
            styles[n] = styles[n - 1];
            n++;
        }
        /* An empty line is as tall as its font, unless a marker is on
           it (OP-141). */
        render_tile(chars, n, n == 0 && nfirst == 0 ? empty : NULL,
                    &l->piece, &tile);
        tiles = arena_calloc(&l->piece, nfirst + 1, sizeof *tiles);
        for (i = 0; i < nfirst; i++) {
            tiles[ntiles++] = pre[i];
            if (pre[i].x < left) {
                left = pre[i].x;
            }
        }
        if (n > 0 || nfirst == 0) {
            tiles[ntiles].tile = &tile;
            tiles[ntiles].x = x;
            tiles[ntiles].styles = styles;
            ntiles++;
        }
        /* OP-142: justify spreads every piece of a line but its last. */
        if (l->align == CONFIG_ALIGN_JUSTIFY && p->more && avail > 0) {
            justify(l, chars, n, &tile, avail);
        } else {
            shift = align_shift(l, left, x + (long)tile.width);
        }
        gap_before(l, k == 0 ? gap : floor0(l->spacing.wrapped));
        emit(l, tiles, ntiles, shift);
        /* Only the piece being drawn is kept. */
        arena_free(&l->piece);
    }
}

/* ------------------------------------------------------------------ */
/* Gaps and markers that wait.                                          */

/* The style whose padding a block takes: its own (OP-141). */
static const struct style *block_style(struct layout *l,
                                       const struct md_block *b)
{
    return style_get(l->styles, style_block(b), THEME_PLAIN);
}

/*
 * The gap before a block's first line (OP-20, OP-26, OP-59, OP-141): the
 * paragraph gap after blank lines, and at a new input (OP-35), else the
 * line gap; plus the padding below the block before and above this one;
 * floored at zero. The rest of a block that a directive split goes on as
 * its next line would, with no new padding (OP-106).
 */
static int block_gap(const struct layout *l, const struct md_block *b,
                     int pad_above)
{
    long base = b->blank_before || l->input_start ? l->spacing.paragraph
                                                  : l->spacing.line;

    if (b->continued && !l->input_start) {
        return floor0(base);
    }
    return floor0(base + l->pad_below + pad_above);
}

/* Drops the markers that waited, once they are drawn. */
static void clear_waiting(struct layout *l)
{
    l->waiting = 0;
    l->wait_depth = -1;
    l->npending = 0;
    l->cap_pending = 0;
    l->pending = NULL;
    arena_free(&l->marks);
}

/* The markers that wait, as tiles to place, into *pre and *npre. */
static void waiting_markers(struct layout *l, const struct placed **pre,
                            size_t *npre)
{
    struct placed *p;
    size_t i;

    p = arena_calloc(&l->block, l->npending + 1, sizeof *p);
    for (i = 0; i < l->npending; i++) {
        p[i].tile = &l->pending[i].tile;
        p[i].x = l->pending[i].x;
        p[i].style = l->pending[i].style;
    }
    *pre = p;
    *npre = l->npending;
}

/*
 * Draws the markers that wait on a line of their own: no block inside
 * their items came to take them (OP-140).
 */
static void flush_waiting(struct layout *l)
{
    const struct placed *pre;
    struct line_chars lc;
    size_t npre;

    if (!l->waiting) {
        return;
    }
    if (l->npending > 0) {
        waiting_markers(l, &pre, &npre);
        memset(&lc, 0, sizeof lc);
        layout_line(l, &lc,
                    pre[npre - 1].x + (long)pre[npre - 1].tile->width, pre,
                    npre, l->wait_gap, NULL);
    }
    clear_waiting(l);
}

/*
 * Before a block at depth draws its first line: when it is inside the items
 * that wait, its line is theirs, so it takes their markers and their gap,
 * into *pre, *npre and *gap, and returns 1. Otherwise the markers are drawn
 * on their own first, and it returns 0.
 */
static int take_waiting(struct layout *l, int depth,
                        const struct placed **pre, size_t *npre, int *gap)
{
    *pre = NULL;
    *npre = 0;
    if (!l->waiting) {
        return 0;
    }
    if (depth <= l->wait_depth) {
        flush_waiting(l);
        return 0;
    }
    waiting_markers(l, pre, npre);
    *gap = l->wait_gap;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Blocks.                                                              */

/*
 * The lines of a paragraph, heading, list item or code block, from column
 * base plus their own indentation; pre and gap go with the first.
 */
static void text_lines(struct layout *l, const struct md_block *b, long base,
                       const struct placed *pre, size_t npre, int gap)
{
    const struct style *bs = block_style(l, b);
    size_t i;

    for (i = 0; i < b->nlines; i++) {
        const struct md_line *line = &b->lines[i];
        struct line_chars lc;

        line_chars(l, b, line, &lc);
        layout_line(l, &lc, add_clamped(base, indent_x(l, line->indent)),
                    i == 0 ? pre : NULL, i == 0 ? npre : 0,
                    i == 0 ? gap : floor0(l->spacing.line), first_font(bs));
    }
    /* OP-141: the block's padding below comes after its last line. */
    l->pad_below = bs->pad_below;
}

static void text_block(struct layout *l, const struct md_block *b)
{
    const struct placed *pre;
    size_t npre;
    int taken;
    int gap = 0;

    if (b->nlines == 0) {
        return; /* an empty code block draws nothing */
    }
    taken = take_waiting(l, b->depth, &pre, &npre, &gap);
    if (!taken) {
        gap = block_gap(l, b, block_style(l, b)->pad_above);
    }
    text_lines(l, b, base_x(l, b->depth), pre, npre, gap);
    if (taken) {
        clear_waiting(l);
    }
}

/* Whether font f, or none for NULL, draws every character of s (OP-56). */
static int font_has(const struct figfont *f, const char *s)
{
    size_t len = strlen(s);
    size_t i = 0;

    while (i < len) {
        size_t n;
        uint32_t c = utf8_decode(s + i, len - i, &n);

        if (c == UTF8_INVALID) {
            return 0;
        }
        if (f == NULL ? utf8_width(c) < 0 : render_glyph(f, c) == NULL) {
            return 0;
        }
        i += n;
    }
    return 1;
}

/*
 * Draws the marker of item b, into *m: its string, then a space, in the
 * font chosen for it (OP-56, OP-140). Returns 0 when the marker is empty,
 * so it draws nothing and takes no room.
 */
static int draw_marker(struct layout *l, const struct md_block *b,
                       struct layout_marker *m)
{
    const struct style_marker *sm = style_marker(l->styles, b->depth);
    const struct style_chain *chain = &sm->style.chain;
    struct style *st = arena_calloc(&l->marks, 1, sizeof *st);
    struct render_char *rc;
    char number[32];
    const char *text = NULL;
    size_t ncand;
    size_t len;
    size_t n = 0;
    size_t s;
    size_t i;

    *st = sm->style;
    if (b->ordered) {
        /* OP-56: numbered as in CommonMark, with the source's delimiter. */
        snprintf(number, sizeof number, "%lld%c", b->number, b->marker);
        ncand = 1;
    } else {
        ncand = sm->markers.count;
    }
    /*
     * OP-56: the first string in every font of the entry's list, the
     * default font last (OP-03), then the second string, and so on. A
     * string is usable in a font only when the font draws all of it, so a
     * marker is never split across fonts.
     */
    for (s = 0; s < ncand && text == NULL; s++) {
        const char *cand = b->ordered ? number : sm->markers.items[s];

        for (i = 0; i <= chain->count; i++) {
            const struct style_font *f = i < chain->count
                                             ? &chain->fonts[i]
                                             : &chain->default_font;

            if (font_has(f->font, cand)) {
                text = cand;
                st->chain.fonts = i < chain->count ? f : NULL;
                st->chain.count = i < chain->count ? 1 : 0;
                break;
            }
            if (f->font == NULL) {
                break; /* OP-135: none ends its list */
            }
        }
    }
    if (text == NULL) {
        /* OP-140: no string is usable: the first is drawn as text is. */
        if (ncand == 0) {
            return 0;
        }
        text = b->ordered ? number : sm->markers.items[0];
    }
    /* OP-140: an empty marker draws nothing and takes no room. */
    if (text[0] == '\0') {
        return 0;
    }
    len = strlen(text);
    rc = arena_calloc(&l->marks, len + 1, sizeof *rc);
    for (i = 0; i < len;) {
        size_t k;

        rc[n].c = utf8_decode(text + i, len - i, &k);
        rc[n].bytes = text + i;
        rc[n].nbytes = k;
        rc[n].chain = &st->chain;
        n++;
        i += k;
    }
    /* OP-140: a space after the marker, as in the source. */
    rc[n].c = ' ';
    rc[n].chain = &st->chain;
    n++;
    render_tile(rc, n, NULL, &l->marks, &m->tile);
    m->style = st;
    return 1;
}

static void item_block(struct layout *l, const struct md_block *b)
{
    const struct style *bs = block_style(l, b);
    const struct placed *pre;
    struct layout_marker *m;
    size_t npre;
    long marker_x;
    int taken;
    int gap = 0;

    if (b->continued) {
        /*
         * OP-106: the rest of an item that a directive split goes on at
         * the item's content column, with no new marker.
         */
        if (b->nlines > 0) {
            text_lines(l, b, content_at(l, b->depth), NULL, 0,
                       block_gap(l, b, bs->pad_above));
        }
        return;
    }
    taken = take_waiting(l, b->depth, &pre, &npre, &gap);
    if (!taken) {
        gap = block_gap(l, b, bs->pad_above);
        l->waiting = 1;
        l->wait_gap = gap;
    }
    /* OP-102, OP-140: the marker goes at the item's indentation. */
    marker_x = clamp_x(l, add_clamped(base_x(l, b->depth),
                                      indent_x(l, b->indent)));
    if (l->npending == l->cap_pending) {
        size_t cap = l->cap_pending == 0 ? 4 : l->cap_pending * 2;

        l->pending = arena_realloc(&l->marks, l->pending,
                                   l->cap_pending * sizeof *l->pending,
                                   cap * sizeof *l->pending);
        l->cap_pending = cap;
    }
    m = &l->pending[l->npending];
    m->x = marker_x;
    if (draw_marker(l, b, m)) {
        l->npending++;
        set_content(l, b->depth, add_clamped(marker_x, (long)m->tile.width));
    } else {
        set_content(l, b->depth, marker_x);
    }
    l->wait_depth = b->depth;
    if (b->nlines == 0) {
        /*
         * OP-140: a heading, rule, code block or item that starts on the
         * marker's line draws it: the item waits for that block.
         */
        return;
    }
    waiting_markers(l, &pre, &npre);
    text_lines(l, b, content_at(l, b->depth), pre, npre, l->wait_gap);
    clear_waiting(l);
}

/* A rule (OP-19): its pattern, printed as characters. */
static void rule_block(struct layout *l, const struct md_block *b)
{
    const struct style_rule *r = style_rule(l->styles);
    const struct style *st = &r->style;
    struct style_chain *plain;
    const struct placed *pre;
    size_t npre;
    size_t length;
    long x;
    int taken;
    int first = 1;
    int gap = 0;
    int rep;
    size_t s;

    taken = take_waiting(l, b->depth, &pre, &npre, &gap);
    if (!taken) {
        gap = block_gap(l, b, st->pad_above);
    }
    x = clamp_x(l, add_clamped(base_x(l, b->depth), indent_x(l, b->indent)));
    /*
     * OP-19: length printed characters, or to the width. OP-143: with no
     * width limit and no length, each string is printed once.
     */
    if (r->length > 0) {
        length = (size_t)r->length;
    } else if (l->opt.width > 0) {
        length = (size_t)(l->opt.width - x);
    } else {
        length = 0;
    }
    /* OP-19: printed as characters, as the pseudo-font none prints them. */
    plain = arena_calloc(&l->block, 1, sizeof *plain);
    for (rep = 0; rep < r->repeat; rep++) {
        for (s = 0; s < r->pattern.count; s++) {
            const char *str = r->pattern.items[s];
            size_t len = strlen(str);
            struct line_chars lc;
            struct render_tile tile;
            struct placed *tiles;
            size_t ntiles = 0;
            size_t used = 0;
            size_t i = 0;
            long left = x;
            int grew = 0;

            memset(&lc, 0, sizeof lc);
            /* OP-19: each string repeats until its line is long enough. */
            while (len > 0) {
                size_t k;
                uint32_t c;
                int w;

                if (i == len) {
                    if (length == 0 || !grew) {
                        break;
                    }
                    i = 0;
                    grew = 0;
                }
                c = utf8_decode(str + i, len - i, &k);
                w = c == UTF8_INVALID ? 1 : utf8_width(c);
                if (w < 0) {
                    w = 1; /* drawn as a one-column gap (OP-144) */
                }
                if (length > 0 && used + (size_t)w > length) {
                    break;
                }
                push_char(l, &lc, c, str + i, k, st);
                lc.rc[lc.n - 1].chain = plain;
                used += (size_t)w;
                grew |= w > 0;
                i += k;
            }
            render_tile(lc.rc, lc.n, NULL, &l->block, &tile);
            tiles = arena_calloc(&l->block, npre + 1, sizeof *tiles);
            if (first) {
                for (i = 0; i < npre; i++) {
                    tiles[ntiles++] = pre[i];
                    if (pre[i].x < left) {
                        left = pre[i].x;
                    }
                }
            }
            tiles[ntiles].tile = &tile;
            tiles[ntiles].x = x;
            tiles[ntiles].style = st;
            ntiles++;
            /* OP-19: the lines of a rule follow one another, no gap. */
            gap_before(l, first ? gap : 0);
            /* OP-142: aligned as text is; justify draws it leading. */
            emit(l, tiles, ntiles,
                 align_shift(l, left, x + (long)tile.width));
            arena_free(&l->piece);
            first = 0;
        }
    }
    l->pad_below = st->pad_below;
    if (taken) {
        clear_waiting(l);
    }
}

/*
 * A pause (OP-24): its prompt, line by line, drawn as the pseudo-font none
 * draws text (OP-144), for the sink to show while it waits. It is printed
 * as raw characters, so it is neither indented, aligned nor wrapped, and it
 * takes no style. OP-164: each line keeps every cell, the blanks that end
 * it too, since the last one places the cursor.
 */
static void pause_block(struct layout *l, const struct md_block *b)
{
    /* All zero: no fonts, and none as the default font (OP-18). */
    struct style *plain = arena_calloc(&l->block, 1, sizeof *plain);
    const char *p = b->prompt;
    size_t len = b->prompt_len;
    struct layout_row *rows;
    size_t nrows = 1;
    size_t start = 0;
    size_t i;

    if (len == 0) {
        /* OP-24, proposed: with no prompt text, nothing is shown. */
        l->sink.pause(l->sink.ctx, NULL, 0);
        return;
    }
    for (i = 0; i < len; i++) {
        nrows += p[i] == '\n';
    }
    rows = arena_calloc(&l->block, nrows, sizeof *rows);
    nrows = 0;
    for (i = 0; i <= len; i++) {
        struct line_chars lc;
        struct render_tile tile;
        struct layout_cell *cells;
        size_t col = 0;
        size_t c;

        if (i < len && p[i] != '\n') {
            continue;
        }
        memset(&lc, 0, sizeof lc);
        /* OP-143: a tab advances to the next multiple of 4 columns. */
        push_text(l, &lc, p + start, i - start, plain, &col);
        render_tile(lc.rc, lc.n, NULL, &l->block, &tile);
        cells = arena_calloc(&l->block, tile.width > 0 ? tile.width : 1,
                             sizeof *cells);
        for (c = 0; c < tile.width; c++) {
            const struct render_cell *rc = render_cell_at(&tile, 0, c);

            cells[c].ch = rc->ch;
            cells[c].marks = rc->marks;
            cells[c].style = NULL;
        }
        rows[nrows].cells = cells;
        rows[nrows].n = tile.width;
        nrows++;
        start = i + 1;
    }
    l->sink.pause(l->sink.ctx, rows, nrows);
}

/* ------------------------------------------------------------------ */
/* The module's interface.                                              */

void layout_open(struct layout *l, struct styles *s,
                 const struct layout_options *opt,
                 const struct layout_sink *sink)
{
    memset(l, 0, sizeof *l);
    l->styles = s;
    l->opt = *opt;
    l->sink = *sink;
    l->spacing = style_spacing(s);
    l->align = opt->align;
    l->wait_depth = -1;
    arena_init(&l->keep);
    arena_init(&l->block);
    arena_init(&l->piece);
    arena_init(&l->scratch);
    arena_init(&l->marks);
}

void layout_input(struct layout *l)
{
    /* OP-63: each input file starts with the config's alignment. */
    l->align = l->opt.align;
    /* OP-35: an input starts as if a blank line came before it. */
    l->input_start = 1;
    l->ncontent = 0;
}

/* OP-27: the align directive; default is the config's alignment. */
static void set_align(struct layout *l, enum md_align a)
{
    switch (a) {
    case MD_ALIGN_LEADING:
        l->align = CONFIG_ALIGN_LEADING;
        break;
    case MD_ALIGN_TRAILING:
        l->align = CONFIG_ALIGN_TRAILING;
        break;
    case MD_ALIGN_HCENTER:
        l->align = CONFIG_ALIGN_HCENTER;
        break;
    case MD_ALIGN_JUSTIFY:
        l->align = CONFIG_ALIGN_JUSTIFY;
        break;
    case MD_ALIGN_DEFAULT:
        l->align = l->opt.align;
        break;
    }
}

void layout_block(struct layout *l, const struct md_block *b)
{
    switch (b->type) {
    case MD_DIRECTIVE:
        if (b->directive == MD_ALIGN) {
            set_align(l, b->align);
        } else {
            /* OP-106: a marker before a pause shows before it. */
            flush_waiting(l);
            pause_block(l, b);
        }
        break;
    case MD_ITEM:
        item_block(l, b);
        break;
    case MD_RULE:
        rule_block(l, b);
        break;
    case MD_PARAGRAPH:
    case MD_HEADING:
    case MD_CODE_BLOCK:
        text_block(l, b);
        break;
    }
    /* § Architecture, design rules: only the current block's rows. */
    arena_free(&l->block);
}

void layout_input_end(struct layout *l)
{
    flush_waiting(l);
    arena_free(&l->block);
}

void layout_close(struct layout *l)
{
    arena_free(&l->keep);
    arena_free(&l->block);
    arena_free(&l->piece);
    arena_free(&l->scratch);
    arena_free(&l->marks);
    memset(l, 0, sizeof *l);
}
