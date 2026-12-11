/*
 * render: drawing text in fonts. See render.h.
 */
#include "render.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "diag.h"
#include "utf8.h"

/* The space, whose width a gap takes (OP-03, step 5). */
#define SPACE 0x20

const struct figfont *render_font(const struct render_chain *chain,
                                  size_t i)
{
    if (i < chain->count) {
        return chain->fonts[i];
    }
    return i == chain->count ? chain->default_font : NULL;
}

/*
 * OP-03, step 2: the other case of c, or c when it has none, as a digit or
 * a symbol does. Only letters have another case. Beyond ASCII, towupper
 * and towlower decide, in the UTF-8 locale main sets (OP-71); ASCII is
 * mapped here, whatever the locale.
 */
static uint32_t other_case(uint32_t c)
{
    wint_t o;

    if (c < 0x80) {
        if (c >= 'a' && c <= 'z') {
            return c - 'a' + 'A';
        }
        if (c >= 'A' && c <= 'Z') {
            return c - 'A' + 'a';
        }
        return c;
    }
    o = towupper((wint_t)c);
    if ((uint32_t)o == c) {
        o = towlower((wint_t)c);
    }
    if ((uint32_t)o > 0x10FFFF
        || ((uint32_t)o >= 0xD800 && (uint32_t)o <= 0xDFFF)) {
        return c;
    }
    return (uint32_t)o;
}

/*
 * The font's own glyph for c. OP-123: an empty FIGcharacter, every row of
 * it empty, is what the FIGfont standard tells authors to put where they
 * do not define a required character, so it counts as missing and the
 * character goes on down the chain instead of vanishing.
 */
static const struct figfont_glyph *own_glyph(const struct figfont *font,
                                             uint32_t c)
{
    const struct figfont_glyph *g = figfont_glyph(font, c);
    int r;

    if (g == NULL) {
        return NULL;
    }
    for (r = 0; r < font->height; r++) {
        if (g->rows[r].len > 0) {
            return g;
        }
    }
    return NULL;
}

const struct figfont_glyph *render_glyph(const struct figfont *font,
                                         uint32_t c)
{
    const struct figfont_glyph *g = own_glyph(font, c);
    uint32_t o;

    if (g != NULL) {
        return g;
    }
    o = other_case(c);
    return o != c ? own_glyph(font, o) : NULL;
}

/*
 * OP-03, steps 1 to 4: the glyph for c from the first font of the chain
 * that can draw it, with that font's place in *font. Returns 1 when a font
 * draws c: *glyph is its glyph, or NULL when the pseudo-font none draws c as
 * itself. Returns 0 when no font can.
 *
 * OP-18, OP-135: none draws every character it can print, so it ends its
 * list. A character with no width at all, such as a control character, is
 * one it cannot print (OP-144): printing it would hand the terminal a
 * command, so it is a missing glyph.
 */
static int find(const struct render_chain *chain, uint32_t c, size_t *font,
                const struct figfont_glyph **glyph)
{
    size_t i;

    for (i = 0; i <= chain->count; i++) {
        const struct figfont *f = render_font(chain, i);
        const struct figfont_glyph *g;

        if (f == NULL) {
            if (utf8_width(c) < 0) {
                return 0;
            }
            *font = i;
            *glyph = NULL;
            return 1;
        }
        g = render_glyph(f, c);
        if (g != NULL) {
            *font = i;
            *glyph = g;
            return 1;
        }
    }
    return 0;
}

/*
 * OP-03, step 5: a gap the width of a space. OP-124: the space is the one
 * the chain would draw, normally the current font's; with none anywhere,
 * the gap is one column wide, as it is when none draws the space.
 */
static void gap(const struct render_chain *chain, struct render_pick *out)
{
    out->gap = 1;
    out->plain = 0;
    if (!find(chain, SPACE, &out->font, &out->glyph)) {
        out->font = 0;
        out->glyph = NULL;
    }
}

/*
 * Whether c can stand in a warning as itself: a character that takes up
 * columns, so not a control character, a combining mark or a format
 * character, which are named by their code points alone.
 */
static int printable(uint32_t c)
{
    if (c < 0x80) {
        return c >= 0x20 && c < 0x7F;
    }
    return iswprint((wint_t)c) && wcwidth((wchar_t)c) > 0;
}

void render_pick(const struct render_chain *chain, uint32_t c,
                 struct render_pick *out)
{
    out->gap = 0;
    if (find(chain, c, &out->font, &out->glyph)) {
        out->plain = out->glyph == NULL;
        return;
    }
    gap(chain, out);
    /*
     * OP-03: the first time a character cannot be drawn in any font, a
     * warning names it. OP-124: one warning per character, which diag
     * prints once however often the character comes back.
     */
    if (printable(c)) {
        char buf[UTF8_MAX + 1];

        buf[utf8_encode(c, buf)] = '\0';
        diag_warn("no font has a glyph for '%s' (U+%04lX); leaving a gap",
                  buf, (unsigned long)c);
    } else {
        diag_warn("no font has a glyph for U+%04lX; leaving a gap",
                  (unsigned long)c);
    }
}

/*
 * OP-22, OP-72: the bytes s[0..n), an invalid sequence, leave one gap,
 * with a warning that names them.
 */
static void invalid(const struct render_chain *chain, const char *s,
                    size_t n, struct render_pick *out)
{
    char hex[3 * UTF8_MAX + 1];
    size_t used = 0;
    size_t i;

    gap(chain, out);
    hex[0] = '\0';
    for (i = 0; i < n && i < UTF8_MAX; i++) {
        used += (size_t)snprintf(hex + used, sizeof hex - used, "%s%02X",
                                 i > 0 ? " " : "",
                                 (unsigned)(unsigned char)s[i]);
    }
    diag_warn("the %s %s %s not valid UTF-8; leaving a gap",
              n > 1 ? "bytes" : "byte", hex, n > 1 ? "are" : "is");
}

size_t render_picks(const struct render_chain *chain, const char *s,
                    size_t len, struct arena *a, struct render_pick **picks)
{
    /* Every character takes at least one byte. */
    struct render_pick *out = arena_calloc(a, len, sizeof *out);
    size_t count = 0;
    size_t i = 0;

    while (i < len) {
        size_t n;
        uint32_t c = utf8_decode(s + i, len - i, &n);

        if (c == UTF8_INVALID) {
            invalid(chain, s + i, n, &out[count]);
        } else {
            render_pick(chain, c, &out[count]);
        }
        count++;
        i += n;
    }
    *picks = out;
    return count;
}

/* ------------------------------------------------------------------ */
/* Tiles.                                                               */

/* What a segment of a piece holds. */
enum seg_kind {
    SEG_FIGURE, /* glyphs of one font in one layout, smushed (smush.c) */
    SEG_PLAIN,  /* characters that none draws as themselves (OP-18) */
    SEG_GAP     /* a missing character's gap (OP-03, OP-124) */
};

/*
 * A run of the piece drawn as one: segments sit side by side, without
 * smushing (OP-03, OP-25).
 */
struct render_segment {
    enum seg_kind kind;
    int height;
    int baseline;

    /* SEG_FIGURE */
    struct smush_figure fig;

    /* SEG_PLAIN: its one row */
    struct render_cell *cells;
    size_t len;
    size_t cap;

    /* SEG_GAP */
    size_t width;
    long owner;
};

struct render_cell *render_cell_at(const struct render_tile *t, int r,
                                   size_t c)
{
    return &t->cells[(size_t)r * t->width + c];
}

void render_line_begin(struct render_line *l, struct arena *a)
{
    memset(l, 0, sizeof *l);
    l->arena = a;
}

static size_t seg_width(const struct render_segment *s)
{
    switch (s->kind) {
    case SEG_FIGURE:
        return s->fig.width;
    case SEG_PLAIN:
        return s->len;
    case SEG_GAP:
        break;
    }
    return s->width;
}

size_t render_line_width(const struct render_line *l)
{
    size_t width = 0;
    size_t i;

    for (i = 0; i < l->nsegs; i++) {
        width += seg_width(&l->segs[i]);
    }
    return width;
}

static struct render_segment *new_seg(struct render_line *l,
                                      enum seg_kind kind)
{
    struct render_segment *s;

    if (l->nsegs == l->cap) {
        size_t cap = l->cap == 0 ? 4 : l->cap * 2;

        l->segs = arena_realloc(l->arena, l->segs, l->cap * sizeof *l->segs,
                                cap * sizeof *l->segs);
        l->cap = cap;
    }
    s = &l->segs[l->nsegs++];
    memset(s, 0, sizeof *s);
    s->kind = kind;
    s->height = 1;
    s->baseline = 1;
    return s;
}

static struct render_segment *last_seg(struct render_line *l)
{
    return l->nsegs > 0 ? &l->segs[l->nsegs - 1] : NULL;
}

/*
 * The chain of ch as render_pick reads it, kept while the characters added
 * share it, as the characters of one run do.
 */
static const struct render_chain *view(struct render_line *l,
                                       const struct style_chain *chain)
{
    size_t i;

    if (l->chain == chain) {
        return &l->view;
    }
    if (chain->count > l->view_cap) {
        l->view_fonts = arena_calloc(l->arena, chain->count,
                                     sizeof *l->view_fonts);
        l->view_cap = chain->count;
    }
    for (i = 0; i < chain->count; i++) {
        l->view_fonts[i] = chain->fonts[i].font;
    }
    l->view.fonts = l->view_fonts;
    l->view.count = chain->count;
    l->view.default_font = chain->default_font.font;
    l->chain = chain;
    return &l->view;
}

/* The layout that font i of chain is drawn with (OP-04, OP-49). */
static enum smush_layout layout_of(const struct style_chain *chain, size_t i)
{
    return i < chain->count ? chain->fonts[i].layout
                            : chain->default_font.layout;
}

/*
 * A gap, as wide as glyph, a space of font f, or one column when there is
 * none (OP-124). It sits beside its neighbors without smushing, so it is
 * as wide as a space whatever is around it.
 */
static void add_gap(struct render_line *l, const struct figfont *f,
                    const struct figfont_glyph *glyph, long owner)
{
    struct render_segment *s = new_seg(l, SEG_GAP);

    s->owner = owner;
    s->width = 1;
    if (f != NULL && glyph != NULL) {
        s->width = smush_glyph_width(f, glyph);
        s->height = f->height;
        s->baseline = f->baseline;
    }
}

static struct render_cell *plain_cell(struct render_line *l,
                                      struct render_segment *s)
{
    struct render_cell *cell;

    if (s->len == s->cap) {
        size_t cap = s->cap == 0 ? 16 : s->cap * 2;

        s->cells = arena_realloc(l->arena, s->cells, s->cap * sizeof *cell,
                                 cap * sizeof *cell);
        s->cap = cap;
    }
    cell = &s->cells[s->len++];
    cell->ch = ' ';
    cell->marks = NULL;
    cell->owner = -1;
    return cell;
}

/*
 * OP-18: c drawn by none, as itself, one row high: one column, or two for
 * a wide character (OP-71). OP-144: a character of no width, such as a
 * combining accent, is drawn after the one before it, in its column.
 */
static void add_plain(struct render_line *l, uint32_t c, long owner)
{
    struct render_segment *s = last_seg(l);
    int width = utf8_width(c);
    struct render_cell *cell;
    char buf[UTF8_MAX + 1];

    if (s == NULL || s->kind != SEG_PLAIN) {
        s = new_seg(l, SEG_PLAIN);
    }
    if (width == 0) {
        size_t old;
        char *marks;

        if (s->len == 0) {
            cell = plain_cell(l, s);
            cell->owner = owner;
        } else {
            cell = &s->cells[s->len - 1];
            while (cell->ch == RENDER_TAIL && cell > s->cells) {
                cell--;
            }
        }
        buf[utf8_encode(c, buf)] = '\0';
        old = cell->marks != NULL ? strlen(cell->marks) : 0;
        marks = arena_alloc(l->arena, old + strlen(buf) + 1);
        memcpy(marks, cell->marks != NULL ? cell->marks : "", old);
        strcpy(marks + old, buf);
        cell->marks = marks;
        return;
    }
    cell = plain_cell(l, s);
    cell->ch = c;
    cell->owner = owner;
    if (width == 2) {
        cell = plain_cell(l, s);
        cell->ch = RENDER_TAIL;
        cell->owner = owner;
    }
}

/*
 * Glyph g of font f, drawn with layout: smushed into the figure before it
 * when that figure has the same font and layout, whatever the styles of
 * the two characters, since only a font change stops smushing (OP-25).
 * OP-145: a change of layout counts as a change of font, so the glyph then
 * starts a figure of its own.
 */
static void add_glyph(struct render_line *l, const struct figfont *f,
                      enum smush_layout layout,
                      const struct figfont_glyph *g, long owner)
{
    struct render_segment *s = last_seg(l);

    if (s == NULL || s->kind != SEG_FIGURE || s->fig.font != f
        || s->fig.mode.layout != smush_mode(f, layout).layout) {
        s = new_seg(l, SEG_FIGURE);
        smush_begin(&s->fig, f, layout, l->arena);
        s->height = f->height;
        s->baseline = f->baseline;
    }
    smush_add_tagged(&s->fig, g, (uint32_t)owner);
}

void render_line_add(struct render_line *l, const struct render_char *ch,
                     long owner)
{
    const struct render_chain *chain = view(l, ch->chain);
    struct render_pick pick;

    if (ch->c == UTF8_INVALID) {
        /* OP-22, OP-72: one gap, with a warning that names the bytes. */
        invalid(chain, ch->bytes, ch->nbytes, &pick);
    } else {
        render_pick(chain, ch->c, &pick);
    }
    if (pick.gap) {
        add_gap(l, render_font(chain, pick.font), pick.glyph, owner);
    } else if (pick.plain) {
        add_plain(l, ch->c, owner);
    } else {
        add_glyph(l, render_font(chain, pick.font),
                  layout_of(ch->chain, pick.font), pick.glyph, owner);
    }
}

void render_line_tile(const struct render_line *l,
                      const struct figfont *empty_font,
                      struct render_tile *out)
{
    int ascent = 0;
    int descent = 0;
    size_t x = 0;
    size_t i;
    size_t n;

    out->width = render_line_width(l);
    if (l->nsegs == 0) {
        out->height = empty_font != NULL ? empty_font->height : 1;
        out->baseline = empty_font != NULL ? empty_font->baseline : 1;
        out->cells = NULL;
        return;
    }
    /* OP-25: every segment sits on the piece's baseline. */
    for (i = 0; i < l->nsegs; i++) {
        const struct render_segment *s = &l->segs[i];

        if (s->baseline > ascent) {
            ascent = s->baseline;
        }
        if (s->height - s->baseline > descent) {
            descent = s->height - s->baseline;
        }
    }
    out->height = ascent + descent;
    out->baseline = ascent;
    n = (size_t)out->height * out->width;
    out->cells = arena_calloc(l->arena, n > 0 ? n : 1, sizeof *out->cells);
    for (i = 0; i < n; i++) {
        out->cells[i].ch = ' ';
        out->cells[i].owner = -1;
    }
    for (i = 0; i < l->nsegs; i++) {
        const struct render_segment *s = &l->segs[i];
        int top = ascent - s->baseline;
        size_t width = seg_width(s);
        size_t c;
        int r;

        for (r = 0; r < s->height; r++) {
            for (c = 0; c < width; c++) {
                struct render_cell *cell = render_cell_at(out, top + r, x + c);

                if (s->kind == SEG_FIGURE) {
                    uint32_t ch = smush_row(&s->fig, r)[c];

                    /* A hardblank shows as a space (figfont.h). */
                    cell->ch = ch == s->fig.font->hardblank ? ' ' : ch;
                    cell->owner = (long)smush_tags(&s->fig, r)[c];
                } else if (s->kind == SEG_PLAIN) {
                    *cell = s->cells[c];
                } else {
                    cell->owner = s->owner;
                }
            }
        }
        x += width;
    }
}

void render_tile(const struct render_char *chars, size_t n,
                 const struct figfont *empty_font, struct arena *a,
                 struct render_tile *out)
{
    struct render_line l;
    size_t i;

    render_line_begin(&l, a);
    for (i = 0; i < n; i++) {
        render_line_add(&l, &chars[i], (long)i);
    }
    render_line_tile(&l, empty_font, out);
}
