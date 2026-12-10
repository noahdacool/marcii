/*
 * render: drawing text in fonts. See render.h.
 */
#include "render.h"

#include <stdio.h>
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
 * that can draw it, with that font's place in *font; NULL when none can.
 */
static const struct figfont_glyph *find(const struct render_chain *chain,
                                        uint32_t c, size_t *font)
{
    size_t i;

    for (i = 0; i <= chain->count; i++) {
        const struct figfont *f = render_font(chain, i);
        const struct figfont_glyph *g;

        if (f == NULL) {
            continue;
        }
        g = render_glyph(f, c);
        if (g != NULL) {
            *font = i;
            return g;
        }
    }
    return NULL;
}

/*
 * OP-03, step 5: a gap the width of a space. OP-124: the space is the one
 * the chain would draw, normally the current font's; with none anywhere,
 * the gap is one column wide.
 */
static void gap(const struct render_chain *chain, struct render_pick *out)
{
    out->gap = 1;
    out->glyph = find(chain, SPACE, &out->font);
    if (out->glyph == NULL) {
        out->font = 0;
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
    out->glyph = find(chain, c, &out->font);
    if (out->glyph != NULL) {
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
