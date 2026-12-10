/*
 * figfont: reading FIGfont (.flf) and TOIlet (.tlf) font files (SPEC.md
 * § Fonts; § Architecture, Fonts; OP-01, OP-05, OP-39, OP-75 to OP-77).
 *
 * The format is the FIGfont Version 2 standard (figfont.txt in FIGlet
 * 2.2.5). A font file holds a header line, comment lines, then the
 * FIGcharacters: the 95 printable ASCII characters and the seven Deutsch
 * characters (Ä Ö Ü ä ö ü ß) in a fixed order, then any number of
 * characters each preceded by a code tag, a line that starts with its
 * character code. A TOIlet font is the same format with the signature
 * "tlf2a" instead of "flf2a", and UTF-8 sub-characters (OP-01). Zipped
 * fonts are not supported (OP-01).
 *
 * Each FIGcharacter is a glyph of `height` rows of sub-characters. A row is
 * read as FIGlet 2.2.5 reads it, because M3 checks marcii's rendering
 * against figlet's: the row loses its trailing whitespace, then its
 * endmarks, the run of equal characters at its end. Hardblanks stay in the
 * rows; whoever draws a glyph prints them as spaces.
 *
 * Sub-characters are Unicode code points. A font file is read as UTF-8,
 * and a byte that is not part of a well-formed UTF-8 sequence is read as
 * the Latin-1 character with that value (OP-76), so the many FIGfonts
 * written in Latin-1, such as FIGlet's own term.flf, draw what their
 * authors drew.
 *
 * What is wrong with a malformed font decides what happens (OP-75):
 *
 * - The font does not load, with a warning saying why, when the file
 *   cannot be read, is zipped, has no flf2/tlf2 signature, has a header
 *   line without the hardblank or one of the five required numbers
 *   (Height, Baseline, Max_Length, Old_Layout, Comment_Lines), has a
 *   header value outside its legal range (see figfont.c), or holds no
 *   complete character at all.
 * - The font loads, with a warning, when its Baseline is outside 1 to
 *   Height (it is moved into that range), when the file ends inside a
 *   character (that character is left out), or when a line that is not a
 *   code tag stands where one should be (the rest of the file is ignored,
 *   as FIGlet does).
 * - The font loads silently, as it does in FIGlet, when the file ends
 *   after any complete character, even before all 102 required ones, so
 *   fonts without the Deutsch characters work; when Max_Length or
 *   Codetag_Count is wrong (marcii uses neither); when the rows of one
 *   character differ in width; and when lines end in CR LF or CR. Blank
 *   lines where a code tag should be are skipped, as TOIlet does. Code
 *   tags may be decimal, octal (leading 0) or hexadecimal (0x), with a
 *   sign; codes that no input character can have (negative ones,
 *   surrogates and those above U+10FFFF) are read and dropped. When two
 *   characters have the same code, the last one counts, as the standard
 *   says.
 *
 * Every warning goes through diag (OP-43, OP-73) and names the file, and
 * the line where it can.
 *
 * A font owns all its memory, which figfont_free releases. Fonts are read
 * once and kept for the whole run (§ Architecture, run sequence, step 5),
 * so they do not use an input's arena.
 */
#ifndef MARCII_FIGFONT_H
#define MARCII_FIGFONT_H

#include <stddef.h>
#include <stdint.h>

#include "arena.h"

/* The two formats marcii reads (OP-01), told apart by the signature. */
enum figfont_format {
    FIGFONT_FLF, /* FIGfont version 2: "flf2a" */
    FIGFONT_TLF  /* TOIlet font: "tlf2a" */
};

/* One row of a glyph. */
struct figfont_row {
    const uint32_t *chars; /* its sub-characters, hardblanks included */
    size_t len;            /* how many; rows of one glyph may differ */
};

/* One FIGcharacter: how the font draws one character. */
struct figfont_glyph {
    uint32_t code;                  /* the character, a Unicode code point */
    const struct figfont_row *rows; /* the font's height rows, top first */
};

/*
 * A font, with the header's values. The fields are read-only for users of
 * the module.
 */
struct figfont {
    const char *name;           /* as given to the loader (OP-02) */
    enum figfont_format format;
    uint32_t hardblank;         /* the sub-character that stands for a
                                   hardblank */
    int height;                 /* rows in every glyph: 1 or more */
    int baseline;               /* rows from the top of a glyph down to its
                                   baseline: 1 to height (OP-25) */
    int max_length;             /* as given; marcii does not use it */
    int old_layout;             /* -1 to 63 */
    int print_direction;        /* 0 left to right, 1 right to left; 0 when
                                   the header has none, as the standard
                                   says */
    int full_layout;            /* 0 to 32767, or -1 when the header has
                                   none */
    int codetag_count;          /* as given, or -1 when the header has
                                   none; marcii does not use it */
    const char *description;    /* the first comment line with a letter
                                   or digit in it, in any script, without
                                   the whitespace around it; "" when there
                                   is none (OP-39, OP-77) */
    size_t codetags_read;       /* complete code-tagged characters in the
                                   file, dropped codes and repeats
                                   included: what Codetag_Count should
                                   say */
    size_t glyph_count;         /* glyphs, one per code */
    const struct figfont_glyph *glyphs; /* sorted by code */
    struct arena arena;         /* holds the font and everything above */
};

/*
 * Reads the font file at path; name is the font's name (OP-02), kept in
 * the font. Returns NULL, after a warning that names path, when the file
 * cannot be read or the font cannot be used (OP-75).
 */
struct figfont *figfont_load(const char *path, const char *name);

/*
 * Reads a font from the len bytes at data, as figfont_load reads a file;
 * origin names the font in warnings, as a file name does. data need not be
 * NUL-terminated.
 */
struct figfont *figfont_parse(const char *data, size_t len, const char *name,
                              const char *origin);

/*
 * OP-05: FIGlet's Standard font, built into the binary, named "Standard".
 * It is the font of last resort, so it always loads; a damaged copy would
 * end the run (tests/unit/test_figfont.c checks that it loads cleanly).
 */
struct figfont *figfont_standard(void);

/* The glyph for code, or NULL when the font has none. */
const struct figfont_glyph *figfont_glyph(const struct figfont *f,
                                          uint32_t code);

/* Frees f and everything in it. f may be NULL. */
void figfont_free(struct figfont *f);

#endif
