/*
 * markdown: the Markdown subset marcii renders. See markdown.h.
 *
 * Parsing has CommonMark's two phases. Block structure is found line by
 * line: list items are containers whose content starts at a content
 * column, and a line stays in an item when it is indented to that column,
 * is blank, or lazily continues a paragraph. A directive at a line's start
 * is found here: it splits the text open around it, which goes on after
 * it (OP-106). Then the text of each paragraph, heading and item is parsed
 * for inlines: backslash escapes, code spans, directives inside lines, and
 * `*` emphasis by CommonMark's delimiter-run algorithm (OP-44). Blocks are
 * queued as they close and handed out one at a time (§ Architecture,
 * design rules).
 *
 * Nothing else is recognized (OP-16): links, HTML, tables and the rest are
 * plain text, so their characters print as typed, and the syntax above
 * still works inside them (OP-105).
 */
#include "markdown.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "diag.h"
#include "utf8.h"

/* U+FFFD, which replaces NUL, as in CommonMark. */
#define REPLACEMENT "\xEF\xBF\xBD"

/* ------------------------------------------------------------------ */
/* Memory: growing arrays and strings in the arena.                    */

/* Makes room for element number count in an array of *cap elements. */
static void *grow(struct arena *a, void *ptr, size_t *cap, size_t count,
                  size_t size)
{
    size_t new_cap;

    if (count < *cap) {
        return ptr;
    }
    new_cap = *cap == 0 ? 8 : *cap * 2;
    if (new_cap < *cap || new_cap > SIZE_MAX / size) {
        diag_out_of_memory();
    }
    ptr = arena_realloc(a, ptr, *cap * size, new_cap * size);
    *cap = new_cap;
    return ptr;
}

#define GROW(a, arr, cap, count) \
    ((arr) = grow((a), (arr), &(cap), (count), sizeof *(arr)))

/* A NUL-terminated string that grows. An all-zero sbuf is empty. */
struct sbuf {
    char *s;
    size_t len;
    size_t cap;
};

static void sbuf_add(struct arena *a, struct sbuf *b, const char *s,
                     size_t n)
{
    if (n > SIZE_MAX - b->len - 1) {
        diag_out_of_memory();
    }
    if (b->len + n + 1 > b->cap) {
        size_t new_cap = b->cap == 0 ? 32 : b->cap;

        while (new_cap < b->len + n + 1) {
            if (new_cap > SIZE_MAX / 2) {
                diag_out_of_memory();
            }
            new_cap *= 2;
        }
        b->s = arena_realloc(a, b->s, b->cap, new_cap);
        b->cap = new_cap;
    }
    if (n > 0) {
        memcpy(b->s + b->len, s, n);
    }
    b->len += n;
    b->s[b->len] = '\0';
}

/* Adds text, with each NUL replaced by U+FFFD. */
static void sbuf_add_text(struct arena *a, struct sbuf *b, const char *s,
                          size_t n)
{
    while (n > 0) {
        const char *nul = memchr(s, '\0', n);
        size_t k = nul == NULL ? n : (size_t)(nul - s);

        sbuf_add(a, b, s, k);
        if (nul == NULL) {
            break;
        }
        sbuf_add(a, b, REPLACEMENT, 3);
        s += k + 1;
        n -= k + 1;
    }
}

/* The string so far, never NULL; the sbuf starts again empty. */
static char *sbuf_take(struct arena *a, struct sbuf *b, size_t *len)
{
    char *s = b->s;

    if (s == NULL) {
        s = arena_strdup(a, "");
    }
    *len = b->len;
    b->s = NULL;
    b->len = 0;
    b->cap = 0;
    return s;
}

/* ------------------------------------------------------------------ */
/* Characters.                                                          */

static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* CommonMark's ASCII punctuation: !"#$%&'()*+,-./ :;<=>?@ [\]^_` {|}~ */
static int is_ascii_punct(char ch)
{
    unsigned char c = (unsigned char)ch;

    return (c >= 0x21 && c <= 0x2F) || (c >= 0x3A && c <= 0x40)
           || (c >= 0x5B && c <= 0x60) || (c >= 0x7B && c <= 0x7E);
}

/*
 * The characters beyond ASCII in the Unicode general categories P
 * (punctuation) and S (symbols), which CommonMark 0.31.2 counts as Unicode
 * punctuation for emphasis. From Unicode 15.1, as Python 3.13 gives it:
 *
 *     import unicodedata
 *     [cp for cp in range(0x80, 0x110000)
 *      if unicodedata.category(chr(cp))[0] in 'PS']
 *
 * with consecutive code points joined into ranges.
 */
static const uint32_t punct_ranges[][2] = {
    { 0x00A1, 0x00A9 }, { 0x00AB, 0x00AC }, { 0x00AE, 0x00B1 },
    { 0x00B4, 0x00B4 }, { 0x00B6, 0x00B8 }, { 0x00BB, 0x00BB },
    { 0x00BF, 0x00BF }, { 0x00D7, 0x00D7 }, { 0x00F7, 0x00F7 },
    { 0x02C2, 0x02C5 }, { 0x02D2, 0x02DF }, { 0x02E5, 0x02EB },
    { 0x02ED, 0x02ED }, { 0x02EF, 0x02FF }, { 0x0375, 0x0375 },
    { 0x037E, 0x037E }, { 0x0384, 0x0385 }, { 0x0387, 0x0387 },
    { 0x03F6, 0x03F6 }, { 0x0482, 0x0482 }, { 0x055A, 0x055F },
    { 0x0589, 0x058A }, { 0x058D, 0x058F }, { 0x05BE, 0x05BE },
    { 0x05C0, 0x05C0 }, { 0x05C3, 0x05C3 }, { 0x05C6, 0x05C6 },
    { 0x05F3, 0x05F4 }, { 0x0606, 0x060F }, { 0x061B, 0x061B },
    { 0x061D, 0x061F }, { 0x066A, 0x066D }, { 0x06D4, 0x06D4 },
    { 0x06DE, 0x06DE }, { 0x06E9, 0x06E9 }, { 0x06FD, 0x06FE },
    { 0x0700, 0x070D }, { 0x07F6, 0x07F9 }, { 0x07FE, 0x07FF },
    { 0x0830, 0x083E }, { 0x085E, 0x085E }, { 0x0888, 0x0888 },
    { 0x0964, 0x0965 }, { 0x0970, 0x0970 }, { 0x09F2, 0x09F3 },
    { 0x09FA, 0x09FB }, { 0x09FD, 0x09FD }, { 0x0A76, 0x0A76 },
    { 0x0AF0, 0x0AF1 }, { 0x0B70, 0x0B70 }, { 0x0BF3, 0x0BFA },
    { 0x0C77, 0x0C77 }, { 0x0C7F, 0x0C7F }, { 0x0C84, 0x0C84 },
    { 0x0D4F, 0x0D4F }, { 0x0D79, 0x0D79 }, { 0x0DF4, 0x0DF4 },
    { 0x0E3F, 0x0E3F }, { 0x0E4F, 0x0E4F }, { 0x0E5A, 0x0E5B },
    { 0x0F01, 0x0F17 }, { 0x0F1A, 0x0F1F }, { 0x0F34, 0x0F34 },
    { 0x0F36, 0x0F36 }, { 0x0F38, 0x0F38 }, { 0x0F3A, 0x0F3D },
    { 0x0F85, 0x0F85 }, { 0x0FBE, 0x0FC5 }, { 0x0FC7, 0x0FCC },
    { 0x0FCE, 0x0FDA }, { 0x104A, 0x104F }, { 0x109E, 0x109F },
    { 0x10FB, 0x10FB }, { 0x1360, 0x1368 }, { 0x1390, 0x1399 },
    { 0x1400, 0x1400 }, { 0x166D, 0x166E }, { 0x169B, 0x169C },
    { 0x16EB, 0x16ED }, { 0x1735, 0x1736 }, { 0x17D4, 0x17D6 },
    { 0x17D8, 0x17DB }, { 0x1800, 0x180A }, { 0x1940, 0x1940 },
    { 0x1944, 0x1945 }, { 0x19DE, 0x19FF }, { 0x1A1E, 0x1A1F },
    { 0x1AA0, 0x1AA6 }, { 0x1AA8, 0x1AAD }, { 0x1B5A, 0x1B6A },
    { 0x1B74, 0x1B7E }, { 0x1BFC, 0x1BFF }, { 0x1C3B, 0x1C3F },
    { 0x1C7E, 0x1C7F }, { 0x1CC0, 0x1CC7 }, { 0x1CD3, 0x1CD3 },
    { 0x1FBD, 0x1FBD }, { 0x1FBF, 0x1FC1 }, { 0x1FCD, 0x1FCF },
    { 0x1FDD, 0x1FDF }, { 0x1FED, 0x1FEF }, { 0x1FFD, 0x1FFE },
    { 0x2010, 0x2027 }, { 0x2030, 0x205E }, { 0x207A, 0x207E },
    { 0x208A, 0x208E }, { 0x20A0, 0x20C0 }, { 0x2100, 0x2101 },
    { 0x2103, 0x2106 }, { 0x2108, 0x2109 }, { 0x2114, 0x2114 },
    { 0x2116, 0x2118 }, { 0x211E, 0x2123 }, { 0x2125, 0x2125 },
    { 0x2127, 0x2127 }, { 0x2129, 0x2129 }, { 0x212E, 0x212E },
    { 0x213A, 0x213B }, { 0x2140, 0x2144 }, { 0x214A, 0x214D },
    { 0x214F, 0x214F }, { 0x218A, 0x218B }, { 0x2190, 0x2426 },
    { 0x2440, 0x244A }, { 0x249C, 0x24E9 }, { 0x2500, 0x2775 },
    { 0x2794, 0x2B73 }, { 0x2B76, 0x2B95 }, { 0x2B97, 0x2BFF },
    { 0x2CE5, 0x2CEA }, { 0x2CF9, 0x2CFC }, { 0x2CFE, 0x2CFF },
    { 0x2D70, 0x2D70 }, { 0x2E00, 0x2E2E }, { 0x2E30, 0x2E5D },
    { 0x2E80, 0x2E99 }, { 0x2E9B, 0x2EF3 }, { 0x2F00, 0x2FD5 },
    { 0x2FF0, 0x2FFF }, { 0x3001, 0x3004 }, { 0x3008, 0x3020 },
    { 0x3030, 0x3030 }, { 0x3036, 0x3037 }, { 0x303D, 0x303F },
    { 0x309B, 0x309C }, { 0x30A0, 0x30A0 }, { 0x30FB, 0x30FB },
    { 0x3190, 0x3191 }, { 0x3196, 0x319F }, { 0x31C0, 0x31E3 },
    { 0x31EF, 0x31EF }, { 0x3200, 0x321E }, { 0x322A, 0x3247 },
    { 0x3250, 0x3250 }, { 0x3260, 0x327F }, { 0x328A, 0x32B0 },
    { 0x32C0, 0x33FF }, { 0x4DC0, 0x4DFF }, { 0xA490, 0xA4C6 },
    { 0xA4FE, 0xA4FF }, { 0xA60D, 0xA60F }, { 0xA673, 0xA673 },
    { 0xA67E, 0xA67E }, { 0xA6F2, 0xA6F7 }, { 0xA700, 0xA716 },
    { 0xA720, 0xA721 }, { 0xA789, 0xA78A }, { 0xA828, 0xA82B },
    { 0xA836, 0xA839 }, { 0xA874, 0xA877 }, { 0xA8CE, 0xA8CF },
    { 0xA8F8, 0xA8FA }, { 0xA8FC, 0xA8FC }, { 0xA92E, 0xA92F },
    { 0xA95F, 0xA95F }, { 0xA9C1, 0xA9CD }, { 0xA9DE, 0xA9DF },
    { 0xAA5C, 0xAA5F }, { 0xAA77, 0xAA79 }, { 0xAADE, 0xAADF },
    { 0xAAF0, 0xAAF1 }, { 0xAB5B, 0xAB5B }, { 0xAB6A, 0xAB6B },
    { 0xABEB, 0xABEB }, { 0xFB29, 0xFB29 }, { 0xFBB2, 0xFBC2 },
    { 0xFD3E, 0xFD4F }, { 0xFDCF, 0xFDCF }, { 0xFDFC, 0xFDFF },
    { 0xFE10, 0xFE19 }, { 0xFE30, 0xFE52 }, { 0xFE54, 0xFE66 },
    { 0xFE68, 0xFE6B }, { 0xFF01, 0xFF0F }, { 0xFF1A, 0xFF20 },
    { 0xFF3B, 0xFF40 }, { 0xFF5B, 0xFF65 }, { 0xFFE0, 0xFFE6 },
    { 0xFFE8, 0xFFEE }, { 0xFFFC, 0xFFFD }, { 0x10100, 0x10102 },
    { 0x10137, 0x1013F }, { 0x10179, 0x10189 }, { 0x1018C, 0x1018E },
    { 0x10190, 0x1019C }, { 0x101A0, 0x101A0 }, { 0x101D0, 0x101FC },
    { 0x1039F, 0x1039F }, { 0x103D0, 0x103D0 }, { 0x1056F, 0x1056F },
    { 0x10857, 0x10857 }, { 0x10877, 0x10878 }, { 0x1091F, 0x1091F },
    { 0x1093F, 0x1093F }, { 0x10A50, 0x10A58 }, { 0x10A7F, 0x10A7F },
    { 0x10AC8, 0x10AC8 }, { 0x10AF0, 0x10AF6 }, { 0x10B39, 0x10B3F },
    { 0x10B99, 0x10B9C }, { 0x10EAD, 0x10EAD }, { 0x10F55, 0x10F59 },
    { 0x10F86, 0x10F89 }, { 0x11047, 0x1104D }, { 0x110BB, 0x110BC },
    { 0x110BE, 0x110C1 }, { 0x11140, 0x11143 }, { 0x11174, 0x11175 },
    { 0x111C5, 0x111C8 }, { 0x111CD, 0x111CD }, { 0x111DB, 0x111DB },
    { 0x111DD, 0x111DF }, { 0x11238, 0x1123D }, { 0x112A9, 0x112A9 },
    { 0x1144B, 0x1144F }, { 0x1145A, 0x1145B }, { 0x1145D, 0x1145D },
    { 0x114C6, 0x114C6 }, { 0x115C1, 0x115D7 }, { 0x11641, 0x11643 },
    { 0x11660, 0x1166C }, { 0x116B9, 0x116B9 }, { 0x1173C, 0x1173F },
    { 0x1183B, 0x1183B }, { 0x11944, 0x11946 }, { 0x119E2, 0x119E2 },
    { 0x11A3F, 0x11A46 }, { 0x11A9A, 0x11A9C }, { 0x11A9E, 0x11AA2 },
    { 0x11B00, 0x11B09 }, { 0x11C41, 0x11C45 }, { 0x11C70, 0x11C71 },
    { 0x11EF7, 0x11EF8 }, { 0x11F43, 0x11F4F }, { 0x11FD5, 0x11FF1 },
    { 0x11FFF, 0x11FFF }, { 0x12470, 0x12474 }, { 0x12FF1, 0x12FF2 },
    { 0x16A6E, 0x16A6F }, { 0x16AF5, 0x16AF5 }, { 0x16B37, 0x16B3F },
    { 0x16B44, 0x16B45 }, { 0x16E97, 0x16E9A }, { 0x16FE2, 0x16FE2 },
    { 0x1BC9C, 0x1BC9C }, { 0x1BC9F, 0x1BC9F }, { 0x1CF50, 0x1CFC3 },
    { 0x1D000, 0x1D0F5 }, { 0x1D100, 0x1D126 }, { 0x1D129, 0x1D164 },
    { 0x1D16A, 0x1D16C }, { 0x1D183, 0x1D184 }, { 0x1D18C, 0x1D1A9 },
    { 0x1D1AE, 0x1D1EA }, { 0x1D200, 0x1D241 }, { 0x1D245, 0x1D245 },
    { 0x1D300, 0x1D356 }, { 0x1D6C1, 0x1D6C1 }, { 0x1D6DB, 0x1D6DB },
    { 0x1D6FB, 0x1D6FB }, { 0x1D715, 0x1D715 }, { 0x1D735, 0x1D735 },
    { 0x1D74F, 0x1D74F }, { 0x1D76F, 0x1D76F }, { 0x1D789, 0x1D789 },
    { 0x1D7A9, 0x1D7A9 }, { 0x1D7C3, 0x1D7C3 }, { 0x1D800, 0x1D9FF },
    { 0x1DA37, 0x1DA3A }, { 0x1DA6D, 0x1DA74 }, { 0x1DA76, 0x1DA83 },
    { 0x1DA85, 0x1DA8B }, { 0x1E14F, 0x1E14F }, { 0x1E2FF, 0x1E2FF },
    { 0x1E95E, 0x1E95F }, { 0x1ECAC, 0x1ECAC }, { 0x1ECB0, 0x1ECB0 },
    { 0x1ED2E, 0x1ED2E }, { 0x1EEF0, 0x1EEF1 }, { 0x1F000, 0x1F02B },
    { 0x1F030, 0x1F093 }, { 0x1F0A0, 0x1F0AE }, { 0x1F0B1, 0x1F0BF },
    { 0x1F0C1, 0x1F0CF }, { 0x1F0D1, 0x1F0F5 }, { 0x1F10D, 0x1F1AD },
    { 0x1F1E6, 0x1F202 }, { 0x1F210, 0x1F23B }, { 0x1F240, 0x1F248 },
    { 0x1F250, 0x1F251 }, { 0x1F260, 0x1F265 }, { 0x1F300, 0x1F6D7 },
    { 0x1F6DC, 0x1F6EC }, { 0x1F6F0, 0x1F6FC }, { 0x1F700, 0x1F776 },
    { 0x1F77B, 0x1F7D9 }, { 0x1F7E0, 0x1F7EB }, { 0x1F7F0, 0x1F7F0 },
    { 0x1F800, 0x1F80B }, { 0x1F810, 0x1F847 }, { 0x1F850, 0x1F859 },
    { 0x1F860, 0x1F887 }, { 0x1F890, 0x1F8AD }, { 0x1F8B0, 0x1F8B1 },
    { 0x1F900, 0x1FA53 }, { 0x1FA60, 0x1FA6D }, { 0x1FA70, 0x1FA7C },
    { 0x1FA80, 0x1FA88 }, { 0x1FA90, 0x1FABD }, { 0x1FABF, 0x1FAC5 },
    { 0x1FACE, 0x1FADB }, { 0x1FAE0, 0x1FAE8 }, { 0x1FAF0, 0x1FAF8 },
    { 0x1FB00, 0x1FB92 }, { 0x1FB94, 0x1FBCA },
};

static int is_punct(uint32_t cp)
{
    size_t lo = 0;
    size_t hi = sizeof punct_ranges / sizeof punct_ranges[0];

    if (cp < 0x80) {
        return is_ascii_punct((char)cp);
    }
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;

        if (cp < punct_ranges[mid][0]) {
            hi = mid;
        } else if (cp > punct_ranges[mid][1]) {
            lo = mid + 1;
        } else {
            return 1;
        }
    }
    return 0;
}

/*
 * CommonMark's Unicode whitespace: the Zs category, tab, line feed, form
 * feed and carriage return.
 */
static int is_space(uint32_t cp)
{
    switch (cp) {
    case 0x09: case 0x0A: case 0x0C: case 0x0D: case 0x20: case 0xA0:
    case 0x1680: case 0x202F: case 0x205F: case 0x3000:
        return 1;
    default:
        return cp >= 0x2000 && cp <= 0x200A;
    }
}

/*
 * The character that starts at s[0..n), or U+FFFD, a symbol, for invalid
 * bytes, as CommonMark implementations read them.
 */
static uint32_t char_at(const char *s, size_t n)
{
    size_t len;
    uint32_t cp = utf8_decode(s, n, &len);

    return cp == UTF8_INVALID ? 0xFFFD : cp;
}

/* The character that ends right before s[i]. */
static uint32_t char_before(const char *s, size_t i)
{
    size_t k = i - 1;
    size_t len;
    uint32_t cp;

    while (k > 0 && i - k < UTF8_MAX && ((unsigned char)s[k] & 0xC0) == 0x80) {
        k--;
    }
    cp = utf8_decode(s + k, i - k, &len);
    if (cp == UTF8_INVALID || len != i - k) {
        return 0xFFFD;
    }
    return cp;
}

/* Compares s[0..n) with the lowercase word w, ignoring ASCII case. */
static int word_is(const char *s, size_t n, const char *w)
{
    size_t i;

    if (strlen(w) != n) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        char c = s[i];

        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != w[i]) {
            return 0;
        }
    }
    return 1;
}

/* The length of the run of c that starts at s[i]. */
static size_t run_length(const char *s, size_t n, size_t i, char c)
{
    size_t j = i;

    while (j < n && s[j] == c) {
        j++;
    }
    return j - i;
}

/* Where "-->" first occurs in s[from..n), or SIZE_MAX. */
struct close_memo {
    int valid;
    size_t from; /* a search from here, */
    size_t at;   /* found "-->" here first (SIZE_MAX: nowhere) */
};

static size_t find_close(struct close_memo *m, const char *s, size_t n,
                         size_t from)
{
    size_t i = from;
    size_t at = SIZE_MAX;

    /* The first "-->" after from is also the first after any later point
       up to it, so searches for one comment after another stay linear. */
    if (m->valid && from >= m->from && from <= m->at) {
        return m->at;
    }
    while (i < n) {
        const char *d = memchr(s + i, '-', n - i);

        if (d == NULL) {
            break;
        }
        i = (size_t)(d - s);
        if (n - i >= 3 && d[1] == '-' && d[2] == '>') {
            at = i;
            break;
        }
        i++;
    }
    m->valid = 1;
    m->from = from;
    m->at = at;
    return at;
}

/* ------------------------------------------------------------------ */
/* Columns. A tab advances to the next multiple of 4 columns, as in     */
/* CommonMark (OP-17), and can be consumed in part.                     */

struct cursor {
    const char *s; /* the line, without its line ending */
    size_t len;
    size_t pos;    /* the next byte not consumed */
    long col;      /* its column; inside s[pos] when a tab is partly used */
    int partial;   /* s[pos] is a tab of which some columns are used */
};

static long tab_stop(long col)
{
    return col - col % 4 + 4;
}

/* The columns of whitespace from the cursor on. */
static long ws_width(const struct cursor *c)
{
    size_t i = c->pos;
    long col = c->col;

    for (; i < c->len && is_blank(c->s[i]); i++) {
        col = c->s[i] == ' ' ? col + 1 : tab_stop(col);
    }
    return col - c->col;
}

/* Consumes n columns of whitespace, which must be there. */
static void skip_cols(struct cursor *c, long n)
{
    long target = c->col + n;

    while (c->col < target) {
        long next = c->s[c->pos] == ' ' ? c->col + 1 : tab_stop(c->col);

        if (next <= target) {
            c->col = next;
            c->pos++;
            c->partial = 0;
        } else {
            c->col = target;
            c->partial = 1;
        }
    }
}

static void skip_ws(struct cursor *c)
{
    skip_cols(c, ws_width(c));
}

static int rest_blank(const struct cursor *c)
{
    size_t i;

    for (i = c->pos; i < c->len; i++) {
        if (!is_blank(c->s[i])) {
            return 0;
        }
    }
    return 1;
}

/* The bytes of whitespace at the start of s[0..n). */
static size_t ws_bytes(const char *s, size_t n)
{
    size_t i = 0;

    while (i < n && is_blank(s[i])) {
        i++;
    }
    return i;
}

/* ------------------------------------------------------------------ */
/* The parser.                                                          */

/* An open list, and its last item. */
struct level {
    int ordered;
    char marker;      /* bullet character or ordered delimiter */
    long long next;   /* the number its next item gets */
    int item_open;    /* the last item is still open */
    long content_col; /* the open item's content column */
    int has_content;  /* the open item holds text or a block */
};

/* A line of paragraph, heading or item text, before inline parsing. */
struct src_line {
    const char *s; /* after the container's indentation, leading
                      whitespace included */
    size_t len;
    size_t ws;     /* bytes of leading whitespace */
    int indent;    /* the line's indent level */
};

enum leaf {
    LEAF_NONE,
    LEAF_PARA,      /* paragraph or item text */
    LEAF_CODE,      /* a fenced code block */
    LEAF_EMPTY_ITEM /* an item whose marker line had no text yet */
};

struct md_parser {
    struct arena *arena;
    int spaces; /* md_options.indent_spaces */

    const char *text;
    size_t len;
    size_t pos;   /* where the next line starts */
    int finished; /* the input is read and everything is closed */

    struct level *levels; /* the open lists, outermost first */
    size_t nlevels;
    size_t cap_levels;

    enum leaf leaf;
    struct md_block *proto; /* the open leaf's block */
    long leaf_col;          /* the content column the leaf's lines count
                               their indentation from */
    struct src_line *plines; /* LEAF_PARA: its lines */
    size_t nplines;
    size_t cap_plines;
    long fence_len;          /* LEAF_CODE: backticks in the opening fence */
    long fence_indent;       /* LEAF_CODE: columns of the fence's
                                indentation, removed from each line */
    struct md_line *clines;  /* LEAF_CODE: its lines */
    size_t nclines;
    size_t cap_clines;

    int blank; /* a blank line came since the last block started */

    struct close_memo memo;

    const struct md_block **queue; /* blocks ready to hand out */
    size_t qhead;
    size_t qlen;
    size_t cap_queue;
};

static int level_of(const struct md_parser *p, long cols)
{
    long level = cols < 0 ? 0 : cols / p->spaces;

    return level > INT_MAX ? INT_MAX : (int)level;
}

static void queue_block(struct md_parser *p, const struct md_block *b)
{
    if (p->qhead == p->qlen) {
        p->qhead = 0;
        p->qlen = 0;
    }
    GROW(p->arena, p->queue, p->cap_queue, p->qlen);
    p->queue[p->qlen++] = b;
}

/* A new block, taking the blank lines seen before it. */
static struct md_block *new_block(struct md_parser *p,
                                  enum md_block_type type, size_t depth,
                                  int indent)
{
    struct md_block *b = arena_calloc(p->arena, 1, sizeof *b);

    b->type = type;
    b->depth = depth > INT_MAX ? INT_MAX : (int)depth;
    b->indent = indent;
    b->blank_before = p->blank;
    b->prompt = "";
    p->blank = 0;
    return b;
}

/* One line with no runs: an empty item's marker line. */
static void set_empty_line(struct md_parser *p, struct md_block *b)
{
    struct md_line *l = arena_calloc(p->arena, 1, sizeof *l);

    b->lines = l;
    b->nlines = 1;
}

static size_t open_items(const struct md_parser *p)
{
    if (p->nlevels == 0) {
        return 0;
    }
    return p->levels[p->nlevels - 1].item_open ? p->nlevels
                                               : p->nlevels - 1;
}

static size_t inline_blocks(struct md_parser *p, struct md_block *proto,
                            const struct src_line *lines, size_t n,
                            int on_marker);

/* Ends the open paragraph, code block or empty item, queueing it. */
static void close_leaf(struct md_parser *p)
{
    if (p->leaf == LEAF_PARA) {
        inline_blocks(p, p->proto, p->plines, p->nplines, 0);
    } else if (p->leaf == LEAF_CODE) {
        p->proto->nlines = p->nclines;
        p->proto->lines = p->nclines == 0
            ? NULL
            : arena_memdup(p->arena, p->clines,
                           p->nclines * sizeof *p->clines);
        queue_block(p, p->proto);
    } else if (p->leaf == LEAF_EMPTY_ITEM && !p->proto->continued) {
        set_empty_line(p, p->proto);
        queue_block(p, p->proto);
    }
    p->leaf = LEAF_NONE;
    p->proto = NULL;
    p->nplines = 0;
    p->nclines = 0;
}

/*
 * Closes the items from depth m on. The list at depth m stays open, so
 * that a following item can join it; deeper lists end with their items.
 */
static void close_items(struct md_parser *p, size_t m)
{
    if (p->nlevels > m + 1) {
        p->nlevels = m + 1;
    }
    if (p->nlevels > m) {
        p->levels[m].item_open = 0;
    }
}

/*
 * Prepares for a block that is not a list item, starting at depth m. When
 * it starts on the marker line of *item, an item opened on this same line,
 * the item is queued first, with no lines. Otherwise the open leaf and the
 * items from depth m on close, and so does the list at depth m: a block
 * between items ends it.
 */
static void start_block(struct md_parser *p, size_t m,
                        struct md_block **item)
{
    if (*item != NULL) {
        queue_block(p, *item);
        *item = NULL;
    } else {
        close_leaf(p);
        close_items(p, m);
        if (p->nlevels > m) {
            p->nlevels = m;
        }
    }
    if (m > 0) {
        p->levels[m - 1].has_content = 1;
    }
}

/* Opens a paragraph, or an item's text when proto is the item. */
static void open_para(struct md_parser *p, struct md_block *proto, long col)
{
    p->leaf = LEAF_PARA;
    p->proto = proto;
    p->leaf_col = col;
    p->nplines = 0;
}

/*
 * Adds a line to the open paragraph: s[0..len), leading whitespace
 * included, whose first character after it is at column col. OP-17,
 * OP-102: each line's leading whitespace sets its own indent level,
 * counted from the content column of the paragraph's container; a lazy
 * line has less, so level 0.
 */
static void para_line(struct md_parser *p, const char *s, size_t len,
                      long col)
{
    struct src_line *l;

    GROW(p->arena, p->plines, p->cap_plines, p->nplines);
    l = &p->plines[p->nplines++];
    l->s = s;
    l->len = len;
    l->ws = ws_bytes(s, len);
    l->indent = level_of(p, col - p->leaf_col);
}

/* ------------------------------------------------------------------ */
/* Block starts.                                                        */

/*
 * An ATX heading (`#` to `######`, then a space, a tab or the end of the
 * line) at the cursor: stores its level and its text, without the
 * optional closing sequence of `#`s, and returns 1.
 */
static int atx_heading(const struct cursor *t, int *level, const char **text,
                       size_t *len)
{
    const char *s = t->s + t->pos;
    size_t n = t->len - t->pos;
    size_t k = run_length(s, n, 0, '#');
    size_t a;
    size_t b;
    size_t h;

    /* `#######` and `#5` are text: only levels 1 to 6 are headings. */
    if (k == 0 || k > 6 || (k < n && !is_blank(s[k]))) {
        return 0;
    }
    a = k + ws_bytes(s + k, n - k);
    b = n;
    while (b > a && is_blank(s[b - 1])) {
        b--;
    }
    /* A closing sequence of #s after a space or a tab is syntax. */
    h = b;
    while (h > a && s[h - 1] == '#') {
        h--;
    }
    if (h < b && (h == a || is_blank(s[h - 1]))) {
        b = h;
        while (b > a && is_blank(s[b - 1])) {
            b--;
        }
    }
    *level = (int)k;
    *text = s + a;
    *len = b - a;
    return 1;
}

/*
 * The opening fence of a code block at the cursor: three or more
 * backticks, whose info string, the language tag, has no backtick in it.
 * Returns the number of backticks, or 0. OP-101: tildes do not make a
 * fence; the table in SPEC.md lists only backticks.
 */
static long fence_open(const struct cursor *t)
{
    const char *s = t->s + t->pos;
    size_t n = t->len - t->pos;
    size_t k = run_length(s, n, 0, '`');

    if (k < 3 || memchr(s + k, '`', n - k) != NULL || k > LONG_MAX) {
        return 0;
    }
    return (long)k;
}

/* A closing fence: at least len backticks and then only whitespace. */
static int fence_close(const struct cursor *t, long len)
{
    const char *s = t->s + t->pos;
    size_t n = t->len - t->pos;
    size_t k = run_length(s, n, 0, '`');

    return k >= (size_t)len && ws_bytes(s + k, n - k) == n - k;
}

/*
 * A horizontal rule: three or more `-`, perhaps with spaces or tabs
 * between and after them, and nothing else. OP-101: only `-` makes a rule,
 * the `---` of SPEC.md's table; `***` and `___` are text.
 */
static int is_rule(const struct cursor *t)
{
    size_t i;
    size_t dashes = 0;

    for (i = t->pos; i < t->len; i++) {
        if (t->s[i] == '-') {
            dashes++;
        } else if (!is_blank(t->s[i])) {
            return 0;
        }
    }
    return dashes >= 3;
}

struct marker {
    int ordered;
    char ch;          /* bullet or ordered delimiter */
    long long number; /* ordered: the number written */
    size_t width;     /* bytes, and so columns */
};

/*
 * A list item marker at the cursor (OP-21, OP-56): `-`, `*` or `+`, or one
 * to nine digits and `.` or `)`, followed by a space, a tab or the end of
 * the line. When the item would interrupt a paragraph, it must have text,
 * and an ordered one must start at 1, as in CommonMark.
 */
static int list_marker(const struct cursor *t, int interrupting,
                       struct marker *mk)
{
    const char *s = t->s + t->pos;
    size_t n = t->len - t->pos;

    if (n == 0) {
        return 0;
    }
    if (s[0] == '-' || s[0] == '*' || s[0] == '+') {
        mk->ordered = 0;
        mk->ch = s[0];
        mk->number = 0;
        mk->width = 1;
    } else {
        size_t k = 0;
        long long number = 0;

        while (k < n && k < 10 && s[k] >= '0' && s[k] <= '9') {
            number = number * 10 + (s[k] - '0');
            k++;
        }
        if (k == 0 || k > 9 || k >= n || (s[k] != '.' && s[k] != ')')) {
            return 0;
        }
        mk->ordered = 1;
        mk->ch = s[k];
        mk->number = number;
        mk->width = k + 1;
    }
    if (mk->width < n && !is_blank(s[mk->width])) {
        return 0;
    }
    if (interrupting) {
        if (ws_bytes(s + mk->width, n - mk->width) == n - mk->width) {
            return 0;
        }
        if (mk->ordered && mk->number != 1) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Directives (SPEC.md § Directives).                                  */

enum {
    DIR_NONE,    /* an ordinary comment, which is text (OP-16) */
    DIR_KNOWN,   /* pause or align */
    DIR_UNKNOWN  /* ignored completely (OP-23) */
};

static int is_dir_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n';
}

/*
 * OP-24: the prompt is everything after `pause`. Leading whitespace goes
 * up to and including the first newline, and trailing whitespace back to
 * and including the last one; whitespace on the far side of those
 * newlines stays. Without a newline, all of it goes.
 */
static char *pause_prompt(struct arena *a, const char *s, size_t n,
                          size_t *len)
{
    struct sbuf b = { NULL, 0, 0 };
    size_t start = 0;
    size_t end;
    size_t i;

    while (start < n && is_dir_space(s[start])) {
        start++;
    }
    for (i = 0; i < start; i++) {
        if (s[i] == '\n') {
            start = i + 1;
            break;
        }
    }
    end = n;
    while (end > start && is_dir_space(s[end - 1])) {
        end--;
    }
    for (i = n; i > end; i--) {
        if (s[i - 1] == '\n') {
            end = i - 1;
            break;
        }
    }
    if (end < start) {
        end = start;
    }
    sbuf_add_text(a, &b, s + start, end - start);
    return sbuf_take(a, &b, len);
}

/*
 * Reads the text of a comment, between `<!--` and `-->`, with line endings
 * as \n. When it begins with the word `@marcii`, it is a directive: a
 * known one is stored in *out. OP-23: `@marcii` and the directive names
 * are case-insensitive, and words may be separated by any whitespace.
 */
static int parse_directive(struct md_parser *p, const char *s, size_t n,
                           struct md_block **out)
{
    static const struct {
        const char *name;
        enum md_align align;
    } aligns[] = {
        { "leading", MD_ALIGN_LEADING },
        { "trailing", MD_ALIGN_TRAILING },
        { "hcenter", MD_ALIGN_HCENTER },
        { "justify", MD_ALIGN_JUSTIFY },
        { "default", MD_ALIGN_DEFAULT },
    };
    struct md_block *b;
    size_t i = 0;
    size_t w;

    while (i < n && is_dir_space(s[i])) {
        i++;
    }
    w = i;
    while (w < n && !is_dir_space(s[w])) {
        w++;
    }
    if (!word_is(s + i, w - i, "@marcii")) {
        return DIR_NONE;
    }
    i = w;
    while (i < n && is_dir_space(s[i])) {
        i++;
    }
    w = i;
    while (w < n && !is_dir_space(s[w])) {
        w++;
    }
    b = arena_calloc(p->arena, 1, sizeof *b);
    b->type = MD_DIRECTIVE;
    b->prompt = "";
    if (word_is(s + i, w - i, "pause")) {
        b->directive = MD_PAUSE;
        b->prompt = pause_prompt(p->arena, s + w, n - w, &b->prompt_len);
        *out = b;
        return DIR_KNOWN;
    }
    if (word_is(s + i, w - i, "align")) {
        size_t k;

        i = w;
        while (i < n && is_dir_space(s[i])) {
            i++;
        }
        w = i;
        while (w < n && !is_dir_space(s[w])) {
            w++;
        }
        /*
         * OP-104: exactly one type, in any case; an align with no type,
         * an unknown one or more words is ignored completely, as an
         * unknown directive is (OP-23).
         */
        k = w;
        while (k < n && is_dir_space(s[k])) {
            k++;
        }
        if (k < n) {
            return DIR_UNKNOWN;
        }
        for (k = 0; k < sizeof aligns / sizeof aligns[0]; k++) {
            if (word_is(s + i, w - i, aligns[k].name)) {
                b->directive = MD_ALIGN;
                b->align = aligns[k].align;
                *out = b;
                return DIR_KNOWN;
            }
        }
    }
    return DIR_UNKNOWN;
}

/*
 * The text of a comment that starts on a line of its own and may run over
 * several lines: text[from..to), with line endings as \n and, on each line
 * after the first, the container's indentation, up to column col, taken
 * off.
 */
static char *comment_text(struct md_parser *p, size_t from, size_t to,
                          long col, size_t *len)
{
    struct sbuf b = { NULL, 0, 0 };
    const char *t = p->text;
    size_t i = from;

    while (i < to) {
        size_t j = i;
        long c = 0;

        while (j < to && t[j] != '\n' && t[j] != '\r') {
            j++;
        }
        sbuf_add(p->arena, &b, t + i, j - i);
        if (j >= to) {
            break;
        }
        sbuf_add(p->arena, &b, "\n", 1);
        j += t[j] == '\r' && j + 1 < to && t[j + 1] == '\n' ? 2 : 1;
        while (j < to && is_blank(t[j])) {
            long next = t[j] == ' ' ? c + 1 : tab_stop(c);

            if (next > col) {
                break;
            }
            c = next;
            j++;
        }
        i = j;
    }
    return sbuf_take(p->arena, &b, len);
}

/* ------------------------------------------------------------------ */
/* Lines.                                                               */

static void code_line(struct md_parser *p, struct cursor *c)
{
    struct cursor t = *c;
    struct sbuf b = { NULL, 0, 0 };
    struct md_line *l;
    long w;

    skip_ws(&t);
    if (fence_close(&t, p->fence_len)) {
        close_leaf(p);
        return;
    }
    /* Up to the fence's own indentation is taken off each line. */
    w = ws_width(c);
    skip_cols(c, w < p->fence_indent ? w : p->fence_indent);
    if (c->partial) {
        /* The rest of a tab that was cut is spaces. */
        long k;

        for (k = tab_stop(c->col) - c->col; k > 0; k--) {
            sbuf_add(p->arena, &b, " ", 1);
        }
        c->pos++;
    }
    sbuf_add_text(p->arena, &b, c->s + c->pos, c->len - c->pos);

    GROW(p->arena, p->clines, p->cap_clines, p->nclines);
    l = &p->clines[p->nclines++];
    l->indent = p->proto->indent;
    l->runs = NULL;
    l->nruns = 0;
    if (b.len > 0) {
        struct md_run *r = arena_calloc(p->arena, 1, sizeof *r);

        r->kind = MD_CODE;
        r->text = sbuf_take(p->arena, &b, &r->len);
        l->runs = r;
        l->nruns = 1;
    }
}

/*
 * A line of text at the cursor, at depth m. It continues the open
 * paragraph when cont is set; it is the text of *item when that item was
 * opened on this line; otherwise it starts a paragraph. col is the column
 * that counts as its first character's, for its indent level.
 */
static void text_line(struct md_parser *p, size_t m, struct md_block **item,
                      int cont, const char *s, size_t len, long col,
                      long container_col)
{
    if (*item != NULL) {
        open_para(p, *item, p->levels[m - 1].content_col);
        *item = NULL;
    } else if (cont) {
        if (p->leaf == LEAF_EMPTY_ITEM) {
            /* The marker line is the item's first, empty, line, unless it
               was given out before a directive (OP-106). */
            open_para(p, p->proto, p->leaf_col);
            if (!p->proto->continued) {
                para_line(p, "", 0, p->leaf_col);
            }
        }
    } else {
        start_block(p, m, item);
        open_para(p, new_block(p, MD_PARAGRAPH, m, 0), container_col);
    }
    if (p->proto->type == MD_ITEM) {
        p->levels[p->proto->depth].has_content = 1;
    }
    para_line(p, s, len, col);
}

/*
 * OP-106: a directive on a line of its own is not content, so the blocks
 * around it are what they would be without it. When text is open, a
 * paragraph's, an item's or an item's empty marker line, it is given out
 * up to the directive, and its continuation stays open for the lines
 * after it, as a directive inside a line splits it (OP-27, OP-63). An item
 * opened on this line goes out with its empty marker line. Returns 1 when
 * an item was opened on this line, whose text may follow on it.
 */
static int split_text(struct md_parser *p, size_t m, struct md_block **item)
{
    struct md_block *proto;
    struct md_block *rest;
    enum leaf leaf = p->leaf;
    long col = p->leaf_col;
    int opened = *item != NULL;
    int given = 0; /* text went out */

    if (opened) {
        proto = *item;
        leaf = LEAF_EMPTY_ITEM;
        col = p->levels[m - 1].content_col;
        set_empty_line(p, proto);
        queue_block(p, proto);
        given = 1;
        *item = NULL;
    } else if (leaf == LEAF_PARA || leaf == LEAF_EMPTY_ITEM) {
        proto = p->proto;
        if (leaf == LEAF_EMPTY_ITEM && !proto->continued) {
            set_empty_line(p, proto);
            queue_block(p, proto);
            given = 1;
        } else if (leaf == LEAF_PARA) {
            given = inline_blocks(p, proto, p->plines, p->nplines, 0) > 0;
        }
    } else {
        return 0;
    }
    /* The rest continues the text only once some of it went out; before
       that, it is the text itself, blank lines before it and all. */
    rest = arena_memdup(p->arena, proto, sizeof *rest);
    rest->continued = proto->continued || given;
    rest->blank_before = given ? 0 : proto->blank_before;
    rest->lines = NULL;
    rest->nlines = 0;
    p->leaf = leaf;
    p->proto = rest;
    p->leaf_col = col;
    p->nplines = 0;
    return opened;
}

/*
 * A comment at a line's start whose text begins with @marcii (OP-23). Like
 * a CommonMark HTML block, it may run over several lines, blank ones too,
 * up to the first `-->` (OP-24's examples). A known directive splits the
 * text open before it, which goes on after it (OP-106); text after the
 * `-->` on its last line is a line of text. An unknown one is ignored
 * completely (OP-23): its lines go as if they had never been typed, and
 * text after it is text of the line it was on. Returns 0, doing nothing,
 * when the comment is not a directive.
 */
static int block_directive(struct md_parser *p, const struct cursor *t,
                           size_t m, struct md_block **item, int cont,
                           long container_col, int indent)
{
    const char *s = t->s + t->pos;
    size_t n = t->len - t->pos;
    size_t open = (size_t)(s - p->text);
    size_t close;
    size_t end;
    size_t line_end;
    size_t line_start;
    char *text;
    size_t tlen;
    struct md_block *dir = NULL;
    int kind;
    long col;

    if (n < 4 || memcmp(s, "<!--", 4) != 0
        || (n > 4 && s[4] == '>')
        || (n > 5 && s[4] == '-' && s[5] == '>')) {
        return 0;
    }
    close = find_close(&p->memo, p->text, p->len, open + 4);
    if (close == SIZE_MAX) {
        return 0;
    }
    text = comment_text(p, open + 4, close, container_col, &tlen);
    kind = parse_directive(p, text, tlen, &dir);
    if (kind == DIR_NONE) {
        return 0;
    }

    /* The line the comment ends on, and where the line after it starts. */
    end = close + 3;
    line_end = end;
    while (line_end < p->len && p->text[line_end] != '\n'
           && p->text[line_end] != '\r') {
        line_end++;
    }
    line_start = close;
    while (line_start > open && p->text[line_start - 1] != '\n'
           && p->text[line_start - 1] != '\r') {
        line_start--;
    }
    p->pos = line_end;
    if (p->pos < p->len) {
        p->pos += p->text[p->pos] == '\r' && p->pos + 1 < p->len
                  && p->text[p->pos + 1] == '\n' ? 2 : 1;
    }
    /* Text after it counts as indented as the comment's own line. */
    if (line_start == open) {
        col = t->col;
    } else {
        struct cursor e;

        e.s = p->text + line_start;
        e.len = line_end - line_start;
        e.pos = 0;
        e.col = 0;
        e.partial = 0;
        col = ws_width(&e);
    }

    if (kind == DIR_KNOWN) {
        if (split_text(p, m, item)) {
            cont = 1;
        }
        dir->depth = m > INT_MAX ? INT_MAX : (int)m;
        dir->indent = indent;
        /* Blank lines before it, with only directives between, count for
           it and for the next block too (OP-106): they are in p->blank,
           or, when text that was only directives took them, in that
           text's rest. */
        dir->blank_before = p->blank
                            || (p->leaf == LEAF_PARA && !p->proto->continued
                                && p->proto->blank_before);
        queue_block(p, dir);
    }
    if (ws_bytes(p->text + end, line_end - end) < line_end - end) {
        text_line(p, m, item, cont, p->text + end, line_end - end, col,
                  container_col);
    } else if (*item != NULL) {
        /* An item with nothing on its marker line but the comment. */
        p->leaf = LEAF_EMPTY_ITEM;
        p->proto = *item;
        p->leaf_col = p->levels[m - 1].content_col;
        *item = NULL;
    }
    return 1;
}

/*
 * The blocks that start on a line, at the cursor, after the m open items
 * it continues; nopen items are open. OP-103: with no indented code
 * blocks, a block can start after any amount of whitespace, which only
 * sets its indent level (OP-17).
 */
static void new_blocks(struct md_parser *p, struct cursor *c, size_t m,
                       size_t nopen)
{
    /* A block here would end the open paragraph. */
    int interrupting = p->leaf == LEAF_PARA && m == nopen;
    /* Text would continue it, lazily, after fewer items. */
    int lazy = p->leaf == LEAF_PARA && m < nopen;
    /* Text continues the open paragraph, or an empty item's marker line,
       in the same container. */
    int cont = interrupting || lazy
               || (p->leaf == LEAF_EMPTY_ITEM && m == nopen);
    struct md_block *item = NULL; /* an item opened on this line */

    for (;;) {
        long container_col = c->col;
        long ind = ws_width(c);
        int indent = level_of(p, ind);
        struct cursor t = *c;
        struct marker mk;
        const char *text;
        size_t len;
        int level;
        long fence;

        skip_ws(&t);
        if (atx_heading(&t, &level, &text, &len)) {
            int on_marker = item != NULL;
            struct md_block *b;
            struct src_line l;

            start_block(p, m, &item);
            b = new_block(p, MD_HEADING, m, indent);
            b->level = level;
            l.s = text;
            l.len = len;
            l.ws = 0;
            l.indent = indent;
            inline_blocks(p, b, &l, 1, on_marker);
            return;
        }
        fence = fence_open(&t);
        if (fence > 0) {
            start_block(p, m, &item);
            p->leaf = LEAF_CODE;
            p->proto = new_block(p, MD_CODE_BLOCK, m, indent);
            p->fence_len = fence;
            p->fence_indent = ind;
            p->nclines = 0;
            return;
        }
        if (is_rule(&t)) {
            start_block(p, m, &item);
            queue_block(p, new_block(p, MD_RULE, m, indent));
            return;
        }
        if (list_marker(&t, interrupting, &mk)) {
            struct level *lv;
            struct md_block *b;
            long after;
            long pad;

            if (item != NULL) {
                /* A list item inside an item, on its marker line. */
                queue_block(p, item);
                item = NULL;
                p->levels[m - 1].has_content = 1;
            } else {
                close_leaf(p);
                close_items(p, m);
            }
            /* An item joins the list at its depth when the bullet or
               the delimiter is the same (OP-56). */
            if (p->nlevels > m && (p->levels[m].ordered != mk.ordered
                                   || p->levels[m].marker != mk.ch)) {
                p->nlevels = m;
            }
            if (p->nlevels == m) {
                GROW(p->arena, p->levels, p->cap_levels, p->nlevels);
                lv = &p->levels[p->nlevels++];
                lv->ordered = mk.ordered;
                lv->marker = mk.ch;
                lv->next = mk.number;
            }
            lv = &p->levels[m];
            b = new_block(p, MD_ITEM, m, indent);
            b->ordered = mk.ordered;
            b->marker = mk.ch;
            /* OP-56: numbered from the first item's number, each later
               item adding one, whatever number it was written with. */
            if (mk.ordered) {
                b->number = lv->next;
                if (lv->next < LLONG_MAX) {
                    lv->next++;
                }
            }
            if (m > 0) {
                p->levels[m - 1].has_content = 1;
            }

            /* The content column: after the marker and 1 to 4 columns of
               whitespace, or 1 when there are more or the line ends. */
            t.pos += mk.width;
            t.col += (long)mk.width;
            t.partial = 0;
            after = ws_width(&t);
            pad = after >= 1 && after <= 4 && !rest_blank(&t) ? after : 1;
            lv->item_open = 1;
            lv->content_col = t.col + pad;
            lv->has_content = 0;
            if (rest_blank(&t)) {
                p->leaf = LEAF_EMPTY_ITEM;
                p->proto = b;
                p->leaf_col = lv->content_col;
                return;
            }
            skip_cols(&t, pad);
            *c = t;
            item = b;
            m++;
            nopen = m;
            interrupting = 0;
            lazy = 0;
            cont = 0;
            continue;
        }
        if (block_directive(p, &t, m, &item, cont, container_col, indent)) {
            return;
        }
        text_line(p, m, &item, cont, c->s + c->pos, c->len - c->pos,
                  c->col + ind, container_col);
        return;
    }
}

static void process_line(struct md_parser *p, const char *s, size_t len)
{
    struct cursor c;
    size_t nopen = open_items(p);
    size_t m = 0;
    int blank;

    c.s = s;
    c.len = len;
    c.pos = 0;
    c.col = 0;
    c.partial = 0;
    blank = rest_blank(&c);

    /* The open items the line continues: an indented line, or a blank
       one, unless the item has nothing in it yet (an item can begin with
       at most one blank line). */
    while (m < nopen) {
        struct level *lv = &p->levels[m];

        if (blank) {
            if (!lv->has_content) {
                break;
            }
        } else {
            long need = lv->content_col - c.col;

            if (ws_width(&c) < need) {
                break;
            }
            skip_cols(&c, need);
        }
        m++;
    }

    if (p->leaf == LEAF_CODE) {
        if (m == nopen) {
            code_line(p, &c);
            return;
        }
        /* A code block ends with its container: it has no lazy lines, so
           even a directive line ends it here (OP-106). */
        close_leaf(p);
    }
    if (blank) {
        close_leaf(p);
        close_items(p, m);
        p->blank = 1;
        return;
    }
    new_blocks(p, &c, m, nopen);
}

/* Reads the line at p->pos and moves p->pos to the next one. */
static void read_line(struct md_parser *p)
{
    const char *s = p->text + p->pos;
    size_t n = p->len - p->pos;
    size_t k = 0;

    while (k < n && s[k] != '\n' && s[k] != '\r') {
        k++;
    }
    p->pos += k;
    if (p->pos < p->len) {
        p->pos += p->text[p->pos] == '\r' && p->pos + 1 < p->len
                  && p->text[p->pos + 1] == '\n' ? 2 : 1;
    }
    process_line(p, s, k);
}

struct md_parser *md_open(struct arena *arena, const char *text, size_t len,
                          const struct md_options *opts)
{
    struct md_parser *p = arena_calloc(arena, 1, sizeof *p);
    size_t bom = utf8_bom_length(text, len);

    p->arena = arena;
    p->spaces = opts->indent_spaces >= 1 ? opts->indent_spaces : 1;
    /* OP-22: a byte-order mark is skipped. */
    p->text = text + bom;
    p->len = len - bom;
    p->leaf = LEAF_NONE;
    return p;
}

const struct md_block *md_next(struct md_parser *p)
{
    while (p->qhead == p->qlen) {
        if (p->finished) {
            return NULL;
        }
        if (p->pos < p->len) {
            read_line(p);
        } else {
            close_leaf(p);
            p->finished = 1;
        }
    }
    return p->queue[p->qhead++];
}

/* ------------------------------------------------------------------ */
/* Inlines.                                                             */

enum tok_type {
    TK_TEXT,
    TK_DELIM,    /* a run of `*` */
    TK_CODE,     /* a code span, or its part on one line */
    TK_BREAK,    /* a line break */
    TK_DIRECTIVE /* a known directive inside the text */
};

struct tok {
    enum tok_type type;
    const char *text; /* TK_TEXT, TK_CODE */
    size_t len;
    size_t line;      /* TK_BREAK, TK_DIRECTIVE: the line that follows */
    struct md_block *dir;
    /* TK_DELIM */
    size_t count;     /* delimiters not used yet */
    size_t orig;      /* the run's length */
    int can_open;
    int can_close;
    long prev;        /* the delimiter stack, as token indices; -1 ends */
    long next;
    /* Emphasis starting (+1) or ending (-1) at this token; tokens between
       an opener and its closer get one of either. */
    int em;
    int strong;
};

struct inliner {
    struct md_parser *p;
    struct arena *a;
    char *buf;         /* the lines, joined by \n */
    size_t n;
    size_t *start;     /* where each line starts in buf */
    size_t *ws;        /* each line's leading whitespace */
    int *indent;       /* each line's indent level */
    size_t nlines;
    size_t line;       /* the line being read */
    struct tok *toks;
    size_t ntoks;
    size_t cap_toks;
    long first_delim;  /* the bottom of the delimiter stack */
    long last_delim;   /* its top */
    struct sbuf text;  /* text not yet made a token */
    struct close_memo memo;
    int on_marker;     /* a list marker shows on the first line */
};

static struct tok *push_tok(struct inliner *in, enum tok_type type)
{
    struct tok *t;

    GROW(in->a, in->toks, in->cap_toks, in->ntoks);
    t = &in->toks[in->ntoks++];
    memset(t, 0, sizeof *t);
    t->type = type;
    t->prev = -1;
    t->next = -1;
    return t;
}

/* Makes the text so far a token; trailing whitespace goes when trim is
   set, at a line break (OP-20), a directive and the end. */
static void flush_text(struct inliner *in, int trim)
{
    struct tok *t;

    if (trim) {
        while (in->text.len > 0 && is_blank(in->text.s[in->text.len - 1])) {
            in->text.s[--in->text.len] = '\0';
        }
    }
    if (in->text.len == 0) {
        return;
    }
    t = push_tok(in, TK_TEXT);
    t->text = sbuf_take(in->a, &in->text, &t->len);
}

static void push_break(struct inliner *in, size_t line)
{
    push_tok(in, TK_BREAK)->line = line;
}

/* Moves in->line to the line that holds buf[i]. */
static void line_at(struct inliner *in, size_t i)
{
    while (in->line + 1 < in->nlines && in->start[in->line + 1] <= i) {
        in->line++;
    }
}

/*
 * A code span (OP-18): a run of backticks, up to the next run of the same
 * length. Its line breaks stay line breaks (OP-20), and the lines after
 * the first lose their leading whitespace, as all text does. If the
 * content begins and ends with a space, counting a line break as one, and
 * is not all spaces, one space goes from each end, as in CommonMark.
 * Without a closing run, the backticks are text.
 */
static size_t code_span(struct inliner *in, size_t i)
{
    const char *b = in->buf;
    size_t r = run_length(b, in->n, i, '`');
    size_t j = i + r;
    size_t (*seg)[2]; /* the content on each line: [from, to) */
    size_t nseg = 1;
    size_t last;
    size_t k;
    int all_spaces = 1;
    int begins;
    int ends;

    for (;;) {
        if (j >= in->n) {
            sbuf_add(in->a, &in->text, b + i, r);
            return i + r;
        }
        if (b[j] == '`') {
            size_t k2 = run_length(b, in->n, j, '`');

            if (k2 == r) {
                break;
            }
            j += k2;
        } else {
            j++;
        }
    }
    flush_text(in, 0);

    for (k = i + r; k < j; k++) {
        nseg += b[k] == '\n';
    }
    seg = arena_calloc(in->a, nseg, sizeof *seg);
    nseg = 0;
    k = i + r;
    for (;;) {
        size_t e = k;

        while (e < j && b[e] != '\n') {
            e++;
        }
        seg[nseg][0] = k;
        seg[nseg][1] = e;
        nseg++;
        if (e >= j) {
            break;
        }
        k = e + 1;
        while (k < j && is_blank(b[k])) {
            k++;
        }
    }

    last = nseg - 1;
    begins = seg[0][1] > seg[0][0] ? b[seg[0][0]] == ' ' : nseg > 1;
    ends = seg[last][1] > seg[last][0] ? b[seg[last][1] - 1] == ' '
                                       : nseg > 1;
    for (k = 0; k < nseg && all_spaces; k++) {
        size_t c;

        for (c = seg[k][0]; c < seg[k][1]; c++) {
            if (b[c] != ' ') {
                all_spaces = 0;
                break;
            }
        }
    }
    if (begins && ends && !all_spaces) {
        if (seg[0][1] > seg[0][0] && b[seg[0][0]] == ' ') {
            seg[0][0]++;
        }
        if (seg[last][1] > seg[last][0] && b[seg[last][1] - 1] == ' ') {
            seg[last][1]--;
        }
    }

    /* One token per line, with a line break between. */
    for (k = 0; k < nseg; k++) {
        if (k > 0) {
            line_at(in, seg[k - 1][1] + 1);
            push_break(in, in->line);
        }
        if (seg[k][1] > seg[k][0]) {
            struct sbuf s = { NULL, 0, 0 };
            struct tok *t;

            sbuf_add_text(in->a, &s, b + seg[k][0], seg[k][1] - seg[k][0]);
            t = push_tok(in, TK_CODE);
            t->text = sbuf_take(in->a, &s, &t->len);
        }
    }
    return j + r;
}

/*
 * A run of `*`: whether it can open or close emphasis depends on the
 * characters around it, as in CommonMark (left- and right-flanking runs).
 * The start and end of the text count as whitespace.
 */
static size_t delim_run(struct inliner *in, size_t i)
{
    size_t r = run_length(in->buf, in->n, i, '*');
    uint32_t before = i == 0 ? '\n' : char_before(in->buf, i);
    uint32_t after = i + r >= in->n ? '\n'
                                    : char_at(in->buf + i + r, in->n - i - r);
    int space_before = is_space(before);
    int space_after = is_space(after);
    int punct_before = is_punct(before);
    int punct_after = is_punct(after);
    struct tok *t;
    long k;

    flush_text(in, 0);
    t = push_tok(in, TK_DELIM);
    t->count = r;
    t->orig = r;
    t->can_open = !space_after
                  && (!punct_after || space_before || punct_before);
    t->can_close = !space_before
                   && (!punct_before || space_after || punct_after);
    k = (long)in->ntoks - 1;
    t->prev = in->last_delim;
    if (in->last_delim >= 0) {
        in->toks[in->last_delim].next = k;
    } else {
        in->first_delim = k;
    }
    in->last_delim = k;
    return i + r;
}

/*
 * `<`: a directive inside the text (OP-27, OP-63), which acts as a line
 * break, so whitespace on both sides of it goes, as around a hard line
 * break. An unknown one is ignored completely (OP-23), and an ordinary
 * comment is text (OP-16).
 */
static size_t comment(struct inliner *in, size_t i)
{
    const char *b = in->buf;
    size_t n = in->n;
    size_t close;
    struct md_block *dir = NULL;
    int kind;
    size_t end;
    struct tok *t;

    if (n - i < 4 || memcmp(b + i, "<!--", 4) != 0
        || (n - i > 4 && b[i + 4] == '>')
        || (n - i > 5 && b[i + 4] == '-' && b[i + 5] == '>')) {
        sbuf_add(in->a, &in->text, "<", 1);
        return i + 1;
    }
    close = find_close(&in->memo, b, n, i + 4);
    kind = close == SIZE_MAX
           ? DIR_NONE
           : parse_directive(in->p, b + i + 4, close - i - 4, &dir);
    if (kind == DIR_NONE) {
        sbuf_add(in->a, &in->text, "<", 1);
        return i + 1;
    }
    end = close + 3;
    line_at(in, close);
    if (kind == DIR_UNKNOWN) {
        return end;
    }
    flush_text(in, 1);
    t = push_tok(in, TK_DIRECTIVE);
    t->dir = dir;
    t->line = in->line;
    while (end < n && is_blank(b[end])) {
        end++;
    }
    return end;
}

static void unlink_delim(struct inliner *in, long k)
{
    struct tok *t = &in->toks[k];

    if (t->prev >= 0) {
        in->toks[t->prev].next = t->next;
    } else {
        in->first_delim = t->next;
    }
    if (t->next >= 0) {
        in->toks[t->next].prev = t->prev;
    } else {
        in->last_delim = t->prev;
    }
}

/*
 * CommonMark's "process emphasis" (0.31.2, appendix), for `*` only:
 * each closer, first to last, takes the nearest opener it can, two
 * delimiters at a time when both runs have two, else one. A pair where
 * one run can both open and close does not match when the run lengths add
 * up to a multiple of 3, unless both are. openers_bottom keeps searches
 * from going back over openers already found not to match.
 */
static void process_emphasis(struct inliner *in)
{
    long bottom[2][3];
    long closer = in->first_delim;
    int a;
    int b;

    for (a = 0; a < 2; a++) {
        for (b = 0; b < 3; b++) {
            bottom[a][b] = -1;
        }
    }
    while (closer >= 0) {
        struct tok *c = &in->toks[closer];
        long *low = &bottom[c->can_open][c->orig % 3];
        long opener = c->prev;

        if (!c->can_close) {
            closer = c->next;
            continue;
        }
        while (opener >= 0 && opener != *low) {
            struct tok *o = &in->toks[opener];
            int odd = (c->can_open || o->can_close) && c->orig % 3 != 0
                      && (o->orig + c->orig) % 3 == 0;

            if (o->can_open && !odd) {
                break;
            }
            opener = o->prev;
        }
        if (opener >= 0 && opener != *low) {
            struct tok *o = &in->toks[opener];
            size_t use = c->count >= 2 && o->count >= 2 ? 2 : 1;
            long between = o->next;

            o->count -= use;
            c->count -= use;
            if (use == 1) {
                in->toks[opener + 1].em++;
                c->em--;
            } else {
                in->toks[opener + 1].strong++;
                c->strong--;
            }
            /* Delimiters between the two are text now. */
            while (between >= 0 && between != closer) {
                long next = in->toks[between].next;

                unlink_delim(in, between);
                between = next;
            }
            if (o->count == 0) {
                unlink_delim(in, opener);
            }
            if (c->count == 0) {
                long next = c->next;

                unlink_delim(in, closer);
                closer = next;
            }
        } else {
            long next = c->next;

            *low = c->prev;
            if (!c->can_open) {
                unlink_delim(in, closer);
            }
            closer = next;
        }
    }
}

/* Splits the tokens into lines of runs, and into blocks at directives. */
struct builder {
    struct inliner *in;
    struct md_block *proto;
    struct md_line *lines;  /* the lines of the block being built */
    size_t nlines;
    size_t cap_lines;
    struct md_run *pieces;  /* the text of the line being built, in pieces */
    size_t npieces;
    size_t cap_pieces;
    int indent;             /* that line's indent level */
    size_t parts;           /* blocks of text queued from this text */
    int directives;         /* directives met */
};

static void add_run(struct builder *bd, enum md_run_kind kind,
                    const char *s, size_t len)
{
    struct md_run *r;

    if (len == 0) {
        return;
    }
    GROW(bd->in->a, bd->pieces, bd->cap_pieces, bd->npieces);
    r = &bd->pieces[bd->npieces++];
    r->kind = kind;
    r->text = s;
    r->len = len;
}

/* Ends the line being built: pieces of one kind next to each other make
   one run. */
static void end_line(struct builder *bd)
{
    struct arena *a = bd->in->a;
    const struct md_run *pc = bd->pieces;
    struct md_run *runs = NULL;
    struct md_line *l;
    size_t nruns = 0;
    size_t i;

    if (bd->npieces > 0) {
        size_t groups = 1;

        for (i = 1; i < bd->npieces; i++) {
            groups += pc[i].kind != pc[i - 1].kind;
        }
        runs = arena_alloc(a, groups * sizeof *runs);
    }
    i = 0;
    while (i < bd->npieces) {
        struct md_run *r = &runs[nruns++];
        size_t j = i + 1;

        while (j < bd->npieces && pc[j].kind == pc[i].kind) {
            j++;
        }
        *r = pc[i];
        if (j > i + 1) {
            struct sbuf b = { NULL, 0, 0 };
            size_t k;

            for (k = i; k < j; k++) {
                sbuf_add(a, &b, pc[k].text, pc[k].len);
            }
            r->text = sbuf_take(a, &b, &r->len);
        }
        i = j;
    }
    GROW(a, bd->lines, bd->cap_lines, bd->nlines);
    l = &bd->lines[bd->nlines++];
    l->indent = bd->indent;
    l->runs = runs;
    l->nruns = nruns;
    bd->npieces = 0;
}

/* Queues a block for the lines built so far. */
static void end_part(struct builder *bd)
{
    struct md_parser *p = bd->in->p;
    struct md_block *b;

    /*
     * A directive at the start or end of the text leaves an empty part,
     * which is dropped, except for a first part that a list marker shows
     * on (OP-106).
     */
    if (bd->directives > 0 && bd->nlines == 0 && bd->npieces == 0
        && !(bd->in->on_marker && bd->parts == 0)) {
        return;
    }
    end_line(bd);
    b = arena_memdup(p->arena, bd->proto, sizeof *b);
    b->lines = arena_memdup(p->arena, bd->lines,
                            bd->nlines * sizeof *bd->lines);
    b->nlines = bd->nlines;
    b->continued = bd->proto->continued || bd->parts > 0;
    /* Blank lines before the text count for its first part, even after a
       directive (OP-26). */
    b->blank_before = bd->parts > 0 ? 0 : bd->proto->blank_before;
    if (b->type != MD_ITEM) {
        b->indent = b->lines[0].indent;
    }
    queue_block(p, b);
    bd->nlines = 0;
    bd->parts++;
}

/* Queues the blocks of the text's tokens; returns how many hold text. */
static size_t build_blocks(struct inliner *in, struct md_block *proto)
{
    static const enum md_run_kind kinds[2][2] = {
        { MD_PLAIN, MD_BOLD },
        { MD_ITALIC, MD_BOLD_ITALIC },
    };
    struct builder bd;
    int em = 0;
    int strong = 0;
    int after_directive = 0;
    size_t i;

    memset(&bd, 0, sizeof bd);
    bd.in = in;
    bd.proto = proto;
    bd.indent = in->indent[0];
    for (i = 0; i < in->ntoks; i++) {
        struct tok *t = &in->toks[i];
        enum md_run_kind kind;

        em += t->em;
        strong += t->strong;
        kind = kinds[em > 0][strong > 0];
        switch (t->type) {
        case TK_TEXT:
            add_run(&bd, kind, t->text, t->len);
            break;
        case TK_DELIM:
            if (t->count > 0) {
                char *s = arena_alloc(in->a, t->count + 1);

                memset(s, '*', t->count);
                s[t->count] = '\0';
                add_run(&bd, kind, s, t->count);
            }
            break;
        case TK_CODE:
            add_run(&bd, MD_CODE, t->text, t->len);
            break;
        case TK_BREAK:
            if (after_directive && bd.npieces == 0) {
                /* The directive was the line break. */
                bd.indent = in->indent[t->line];
                after_directive = 0;
                break;
            }
            end_line(&bd);
            bd.indent = in->indent[t->line];
            break;
        case TK_DIRECTIVE: {
            struct md_block *d = t->dir;

            bd.directives++;
            end_part(&bd);
            d->depth = proto->depth + (proto->type == MD_ITEM);
            d->indent = bd.indent;
            d->blank_before = bd.parts > 0 ? 0 : proto->blank_before;
            queue_block(in->p, d);
            bd.nlines = 0;
            bd.npieces = 0;
            bd.indent = in->indent[t->line];
            after_directive = 1;
            break;
        }
        }
        if (t->type != TK_DIRECTIVE && t->type != TK_BREAK) {
            after_directive = 0;
        }
    }
    end_part(&bd);
    return bd.parts;
}

/*
 * Parses the inline content of lines, the text of proto, and queues the
 * blocks it makes: proto with its lines, split into continued blocks at
 * each directive, and the directives between them. on_marker is set for
 * a heading on its list item's marker line, whose marker shows on the
 * heading's first line, as an item's own does on its first. Returns how
 * many of the blocks hold text: none when the text was only directives.
 */
static size_t inline_blocks(struct md_parser *p, struct md_block *proto,
                            const struct src_line *lines, size_t n,
                            int on_marker)
{
    struct inliner in;
    struct sbuf b = { NULL, 0, 0 };
    size_t i;
    size_t pos;

    if (n == 0) {
        return 0;
    }
    memset(&in, 0, sizeof in);
    in.p = p;
    in.a = p->arena;
    in.nlines = n;
    in.on_marker = on_marker
                   || (proto->type == MD_ITEM && !proto->continued);
    in.start = arena_calloc(in.a, n, sizeof *in.start);
    in.ws = arena_calloc(in.a, n, sizeof *in.ws);
    in.indent = arena_calloc(in.a, n, sizeof *in.indent);
    in.first_delim = -1;
    in.last_delim = -1;
    for (i = 0; i < n; i++) {
        if (i > 0) {
            sbuf_add(in.a, &b, "\n", 1);
        }
        in.start[i] = b.len;
        in.ws[i] = lines[i].ws;
        in.indent[i] = lines[i].indent;
        sbuf_add(in.a, &b, lines[i].s, lines[i].len);
    }
    in.buf = sbuf_take(in.a, &b, &in.n);

    pos = in.ws[0];
    while (pos < in.n) {
        char ch = in.buf[pos];

        if (ch == '\n') {
            /* OP-20: every newline starts a new rendered line. */
            flush_text(&in, 1);
            in.line++;
            push_break(&in, in.line);
            pos = in.start[in.line] + in.ws[in.line];
        } else if (ch == '\\') {
            if (pos + 1 < in.n && in.buf[pos + 1] == '\n') {
                /* A hard line break is a line break like any other. */
                pos++;
            } else if (pos + 1 < in.n && is_ascii_punct(in.buf[pos + 1])) {
                /* OP-62, OP-100: the next character is literal. */
                sbuf_add(in.a, &in.text, in.buf + pos + 1, 1);
                pos += 2;
            } else {
                sbuf_add(in.a, &in.text, "\\", 1);
                pos++;
            }
        } else if (ch == '`') {
            pos = code_span(&in, pos);
        } else if (ch == '*') {
            pos = delim_run(&in, pos);
        } else if (ch == '<') {
            pos = comment(&in, pos);
        } else {
            size_t e = pos + 1;

            while (e < in.n && in.buf[e] != '\n' && in.buf[e] != '\\'
                   && in.buf[e] != '`' && in.buf[e] != '*'
                   && in.buf[e] != '<') {
                e++;
            }
            sbuf_add_text(in.a, &in.text, in.buf + pos, e - pos);
            pos = e;
        }
    }
    flush_text(&in, 1);
    process_emphasis(&in);
    return build_blocks(&in, proto);
}
