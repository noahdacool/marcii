/*
 * smush: layout modes and smushing rules, and drawing one string in one
 * font. See smush.h.
 */
#include "smush.h"

#include <string.h>

#include "diag.h"

/*
 * Full_Layout's horizontal layout values (FIGfont standard, "INTERPRETATION
 * OF LAYOUT PARAMETERS"). The rules take the low six bits.
 */
#define LAYOUT_RULES 63
#define LAYOUT_KERN 64   /* kerning by default */
#define LAYOUT_SMUSH 128 /* smushing by default; wins over 64 */

/* The cells a new figure has room for in each row. */
#define FIRST_CAP 16

/*
 * The font's horizontal layout values, as Full_Layout gives them. A font
 * without Full_Layout takes them from Old_Layout as FIGlet 2.2.5 does
 * (figlet.c, readfont): -1 is full width, 0 kerning, and a positive value
 * smushing by the rules it adds up.
 *
 * OP-112: FIGlet keeps only rules 1 to 5 of Old_Layout (the "& 31" below),
 * so a font without Full_Layout never smushes two hardblanks into one,
 * though the FIGfont standard counts rule 6 in Old_Layout too. marcii
 * follows FIGlet, whose output it is tested against.
 */
static unsigned font_layout(const struct figfont *f)
{
    if (f->full_layout >= 0) {
        return (unsigned)f->full_layout;
    }
    if (f->old_layout < 0) {
        return 0;
    }
    if (f->old_layout == 0) {
        return LAYOUT_KERN;
    }
    return LAYOUT_SMUSH | ((unsigned)f->old_layout & 31);
}

struct smush_mode smush_mode(const struct figfont *f,
                             enum smush_layout layout)
{
    unsigned bits = font_layout(f);
    struct smush_mode m;

    /*
     * OP-48: smush uses the font's rules, which a font gives even when its
     * own layout is full or kern; with none, it smushes universally
     * (figlet -S).
     */
    m.rules = bits & LAYOUT_RULES;
    /* OP-110: a right-to-left font draws right to left, as in FIGlet. */
    m.right_to_left = f->print_direction == 1;
    switch (layout) {
    case SMUSH_FULL:
    case SMUSH_KERN:
    case SMUSH_SMUSH:
        /* OP-04: an override replaces the font's own layout. */
        m.layout = layout;
        break;
    default:
        if (bits & LAYOUT_SMUSH) {
            m.layout = SMUSH_SMUSH;
        } else if (bits & LAYOUT_KERN) {
            m.layout = SMUSH_KERN;
        } else {
            m.layout = SMUSH_FULL;
        }
        break;
    }
    return m;
}

size_t smush_glyph_width(const struct figfont *f,
                         const struct figfont_glyph *g)
{
    size_t width = 0;
    int r;

    for (r = 0; r < f->height; r++) {
        if (g->rows[r].len > width) {
            width = g->rows[r].len;
        }
    }
    return width;
}

/*
 * The sub-character in column c of row r of glyph g. OP-111: a row shorter
 * than the glyph is blank to its right.
 */
static uint32_t glyph_at(const struct figfont_glyph *g, int r, size_t c)
{
    return c < g->rows[r].len ? g->rows[r].chars[c] : ' ';
}

/* Row r of the figure, from its first column. */
static uint32_t *row_at(const struct smush_figure *fig, int r)
{
    return fig->cells + (size_t)r * fig->cap + fig->start;
}

/* The tags of row r, from its first column. */
static uint32_t *tags_at(const struct smush_figure *fig, int r)
{
    return fig->tags + (size_t)r * fig->cap + fig->start;
}

/*
 * Whether c is one of the ASCII characters in set. OP-113: the rules
 * compare whole characters. FIGlet passes a sub-character to strchr, which
 * keeps only its low byte, so it takes U+017C for | and U+015C for \;
 * marcii does not.
 */
static int one_of(uint32_t c, const char *set)
{
    return c != 0 && c < 0x80 && strchr(set, (int)c) != NULL;
}

/*
 * Rule 3's class of c: 1 for |, 2 for / and \, 3 for [ and ], 4 for { and
 * }, 5 for ( and ), 6 for < and >; 0 for any other character.
 */
static int hierarchy_class(uint32_t c)
{
    static const char *const classes[] = { "|", "/\\", "[]", "{}", "()",
                                           "<>" };
    int i;

    for (i = 0; i < 6; i++) {
        if (one_of(c, classes[i])) {
            return i + 1;
        }
    }
    return 0;
}

/*
 * Whether left and right, two visible sub-characters side by side, smush
 * into one, and if so into which, in *out (FIGlet's smushem). left is the
 * one on the left, from the figure or from the glyph width wide that is
 * being added.
 */
static int smush_pair(const struct smush_figure *fig, uint32_t left,
                      uint32_t right, size_t width, uint32_t *out)
{
    uint32_t hardblank = fig->font->hardblank;
    unsigned rules = fig->mode.rules;

    if (fig->mode.layout != SMUSH_SMUSH) {
        return 0;
    }
    /* FIGlet: nothing smushes with a glyph narrower than two columns. */
    if (fig->last_width < 2 || width < 2) {
        return 0;
    }

    if (rules == 0) {
        /*
         * Universal smushing: the later glyph's sub-character wins, which
         * in a right-to-left font is the left one (OP-110). A hardblank
         * always gives way to a visible sub-character.
         */
        if (left == hardblank) {
            *out = right;
        } else if (right == hardblank) {
            *out = left;
        } else {
            *out = fig->mode.right_to_left ? left : right;
        }
        return 1;
    }

    /* Rule 6: two hardblanks make one. No other rule smushes one. */
    if ((rules & SMUSH_RULE_HARDBLANK) && left == hardblank
        && right == hardblank) {
        *out = left;
        return 1;
    }
    if (left == hardblank || right == hardblank) {
        return 0;
    }

    /* Rule 1: two equal sub-characters make one. */
    if ((rules & SMUSH_RULE_EQUAL) && left == right) {
        *out = left;
        return 1;
    }

    /* Rule 2: an underscore gives way to a border character. */
    if (rules & SMUSH_RULE_UNDERSCORE) {
        if (left == '_' && one_of(right, "|/\\[]{}()<>")) {
            *out = right;
            return 1;
        }
        if (right == '_' && one_of(left, "|/\\[]{}()<>")) {
            *out = left;
            return 1;
        }
    }

    /* Rule 3: of two different classes, the later one wins. */
    if (rules & SMUSH_RULE_HIERARCHY) {
        int a = hierarchy_class(left);
        int b = hierarchy_class(right);

        if (a != 0 && b != 0 && a != b) {
            *out = a > b ? left : right;
            return 1;
        }
    }

    /* Rule 4: opposite brackets, braces or parentheses make a bar. */
    if (rules & SMUSH_RULE_PAIR) {
        if ((left == '[' && right == ']') || (left == ']' && right == '[')
            || (left == '{' && right == '}') || (left == '}' && right == '{')
            || (left == '(' && right == ')')
            || (left == ')' && right == '(')) {
            *out = '|';
            return 1;
        }
    }

    /* Rule 5: big X. "<>" does not smush. */
    if (rules & SMUSH_RULE_BIG_X) {
        if (left == '/' && right == '\\') {
            *out = '|';
            return 1;
        }
        if (left == '\\' && right == '/') {
            *out = 'Y';
            return 1;
        }
        if (left == '>' && right == '<') {
            *out = 'X';
            return 1;
        }
    }
    return 0;
}

/*
 * What two overlapping sub-characters show: a blank (space) gives way to
 * the other; two visible ones smush (FIGlet's smushem).
 */
static uint32_t overlay(const struct smush_figure *fig, uint32_t left,
                        uint32_t right, size_t width)
{
    uint32_t out;

    if (left == ' ') {
        return right;
    }
    if (right == ' ') {
        return left;
    }
    if (smush_pair(fig, left, right, width, &out)) {
        return out;
    }
    /*
     * Not reached: overlap() lets two visible sub-characters overlap only
     * where they smush. Keep the later glyph's.
     */
    return fig->mode.right_to_left ? left : right;
}

/*
 * How many columns glyph g, width wide, moves into the figure (FIGlet's
 * smushamt): none under full; under kern and smush, the fewest that any
 * row allows, and never more than the glyph's width.
 *
 * In each row, the side on the left (the figure, or the glyph in a
 * right-to-left font) has its last visible sub-character at some column,
 * and the side on the right has its first one at some column. The glyph
 * can move until those two are side by side, and one column more when they
 * smush. A row with nothing visible on the left lets the glyph move
 * through the whole left side, the edge of an empty figure included; one
 * with nothing visible on the right, through the whole right side.
 */
static size_t overlap(const struct smush_figure *fig,
                      const struct figfont_glyph *g, size_t width)
{
    int rtl = fig->mode.right_to_left;
    size_t left_width = rtl ? width : fig->width;
    size_t right_width = rtl ? fig->width : width;
    size_t most = width;
    int r;

    if (fig->mode.layout == SMUSH_FULL) {
        return 0;
    }
    for (r = 0; r < fig->height; r++) {
        const uint32_t *row = row_at(fig, r);
        size_t end = left_width; /* one past the left's last visible */
        size_t first = 0;        /* the right's first visible */
        uint32_t left = 0;
        uint32_t right = 0;
        uint32_t merged;
        size_t room;

        if (rtl) {
            while (end > 0 && glyph_at(g, r, end - 1) == ' ') {
                end--;
            }
            first = fig->edges[r];
            if (end > 0) {
                left = glyph_at(g, r, end - 1);
            }
            if (first < right_width) {
                right = row[first];
            }
        } else {
            end = fig->edges[r];
            while (first < right_width && glyph_at(g, r, first) == ' ') {
                first++;
            }
            if (end > 0) {
                left = row[end - 1];
            }
            if (first < right_width) {
                right = glyph_at(g, r, first);
            }
        }
        room = first + (left_width - end);
        if (end > 0 && first < right_width
            && smush_pair(fig, left, right, width, &merged)) {
            room++;
        }
        if (room < most) {
            most = room;
        }
    }
    return most;
}

/*
 * Makes room for left more columns before the figure's first and right
 * more after its last. The cells move to a new block of the arena, twice as
 * large or more, with the spare room on the side the figure grows on.
 */
static void reserve(struct smush_figure *fig, size_t left, size_t right)
{
    size_t need;
    size_t cap;
    size_t start;
    uint32_t *cells;
    uint32_t *tags;
    int r;

    if (fig->start >= left && fig->cap - fig->start - fig->width >= right) {
        return;
    }
    if (left > SIZE_MAX - fig->width || right > SIZE_MAX - fig->width - left
        || fig->cap > SIZE_MAX / 2) {
        diag_out_of_memory();
    }
    need = fig->width + left + right;
    cap = fig->cap * 2;
    if (cap < need) {
        cap = need;
    }
    if (cap > SIZE_MAX / sizeof *cells / (size_t)fig->height) {
        diag_out_of_memory();
    }
    cells = arena_alloc(fig->arena,
                        (size_t)fig->height * cap * sizeof *cells);
    tags = arena_alloc(fig->arena, (size_t)fig->height * cap * sizeof *tags);
    start = left > 0 ? cap - fig->width - right : 0;
    for (r = 0; r < fig->height; r++) {
        if (fig->width > 0) {
            memcpy(cells + (size_t)r * cap + start, row_at(fig, r),
                   fig->width * sizeof *cells);
            memcpy(tags + (size_t)r * cap + start, tags_at(fig, r),
                   fig->width * sizeof *tags);
        }
    }
    fig->cells = cells;
    fig->tags = tags;
    fig->cap = cap;
    fig->start = start;
}

void smush_begin(struct smush_figure *fig, const struct figfont *f,
                 enum smush_layout layout, struct arena *a)
{
    memset(fig, 0, sizeof *fig);
    fig->font = f;
    fig->mode = smush_mode(f, layout);
    fig->height = f->height;
    fig->arena = a;
    if ((size_t)f->height > SIZE_MAX / FIRST_CAP / sizeof *fig->cells) {
        diag_out_of_memory();
    }
    fig->cap = FIRST_CAP;
    fig->cells = arena_alloc(a, (size_t)f->height * FIRST_CAP
                                    * sizeof *fig->cells);
    fig->tags = arena_alloc(a, (size_t)f->height * FIRST_CAP
                                   * sizeof *fig->tags);
    /* Every row of an empty figure is blank: 0 either way. */
    fig->edges = arena_calloc(a, (size_t)f->height, sizeof *fig->edges);
    /* A right-to-left figure grows to the left. */
    fig->start = fig->mode.right_to_left ? FIRST_CAP : 0;
}

/*
 * Where the glyph's sub-character c lands on old, a cell of the figure that
 * held tag *tag and now shows shown: the glyph's tag, unless the cell still
 * shows old, because c is blank or gives way to it (a hardblank under
 * universal smushing).
 */
static void retag(uint32_t *cell_tag, uint32_t tag, uint32_t c, uint32_t old,
                  uint32_t shown)
{
    if (c == ' ' || (shown == old && shown != c)) {
        return;
    }
    *cell_tag = tag;
}

void smush_add(struct smush_figure *fig, const struct figfont_glyph *g)
{
    smush_add_tagged(fig, g, 0);
}

void smush_add_tagged(struct smush_figure *fig, const struct figfont_glyph *g,
                      uint32_t tag)
{
    size_t width = smush_glyph_width(fig->font, g);
    size_t moved = overlap(fig, g, width);
    size_t added = width - moved; /* the columns the figure gains */
    size_t k;
    int r;

    /*
     * The glyph covers the figure's last moved columns (its first, right to
     * left). Where it moves past the figure's edge, its columns are blank
     * (see overlap) and are dropped, as FIGlet drops them on the left.
     * OP-110: on the right, in a right-to-left font, FIGlet reads past the
     * end of its line instead, so what it prints there is undefined; marcii
     * drops them too. No FIGlet font has a glyph that gets there.
     */
    if (fig->mode.right_to_left) {
        reserve(fig, added, 0);
        for (r = 0; r < fig->height; r++) {
            uint32_t *row = row_at(fig, r);
            uint32_t *tags = tags_at(fig, r);
            uint32_t *out = row - added;
            size_t first = fig->edges[r] + added;

            for (k = 0; k < width; k++) {
                uint32_t c = glyph_at(g, r, k);

                if (c != ' ' && k < first) {
                    first = k;
                }
                if (k < added) {
                    out[k] = c;
                    tags[(ptrdiff_t)k - (ptrdiff_t)added] = tag;
                } else if (k - added < fig->width) {
                    uint32_t old = row[k - added];

                    row[k - added] = overlay(fig, c, old, width);
                    retag(&tags[k - added], tag, c, old, row[k - added]);
                }
            }
            fig->edges[r] = first;
        }
        fig->start -= added;
    } else {
        reserve(fig, 0, added);
        for (r = 0; r < fig->height; r++) {
            uint32_t *row = row_at(fig, r);
            uint32_t *tags = tags_at(fig, r);

            for (k = 0; k < width; k++) {
                uint32_t c = glyph_at(g, r, k);
                size_t col;

                if (fig->width + k < moved) {
                    continue;
                }
                col = fig->width + k - moved;
                if (col < fig->width) {
                    uint32_t old = row[col];

                    row[col] = overlay(fig, old, c, width);
                    retag(&tags[col], tag, c, old, row[col]);
                } else {
                    row[col] = c;
                    tags[col] = tag;
                }
                if (c != ' ' && col + 1 > fig->edges[r]) {
                    fig->edges[r] = col + 1;
                }
            }
        }
    }
    fig->width += added;
    fig->last_width = width;
}

size_t smush_add_chars(struct smush_figure *fig, const uint32_t *chars,
                       size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        const struct figfont_glyph *g = figfont_glyph(fig->font, chars[i]);

        if (g == NULL) {
            break;
        }
        smush_add(fig, g);
    }
    return i;
}

const uint32_t *smush_row(const struct smush_figure *fig, int r)
{
    return row_at(fig, r);
}

const uint32_t *smush_tags(const struct smush_figure *fig, int r)
{
    return tags_at(fig, r);
}
