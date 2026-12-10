/*
 * utf8: UTF-8 decoding and display width (SPEC.md § Architecture, Support;
 * § Markdown support, OP-22).
 *
 * Text is UTF-8 throughout (CLAUDE.md), and input is UTF-8 whatever the
 * locale says (OP-22). A byte-order mark at the start of an input is
 * skipped, and invalid bytes are treated as missing glyphs, so the decoder
 * reports them instead of guessing a character; the caller draws the gap
 * and prints the warning.
 *
 * Display width comes from wcwidth (§ Implementation), which measures in
 * the locale's character set. utf8_init_locale makes that a UTF-8 one
 * (OP-71).
 */
#ifndef MARCII_UTF8_H
#define MARCII_UTF8_H

#include <stddef.h>
#include <stdint.h>

/* What utf8_decode returns for an ill-formed sequence: not a code point. */
#define UTF8_INVALID UINT32_C(0xFFFFFFFF)

/* The longest UTF-8 sequence, in bytes. */
#define UTF8_MAX 4

/*
 * OP-71: sets LC_CTYPE, and only LC_CTYPE, to a UTF-8 locale, so that
 * wcwidth measures Unicode characters: the user's own locale when it uses
 * UTF-8, otherwise the first of C.UTF-8, C.utf8, en_US.UTF-8 and UTF-8 that
 * exists. Returns 1 when a UTF-8 locale is set; 0, with the C locale, when
 * there is none (see utf8_width). main calls this first.
 */
int utf8_init_locale(void);

/*
 * OP-22: the length of the byte-order mark (EF BB BF) at the start of
 * s[0..len): 3, or 0 when there is none.
 */
size_t utf8_bom_length(const char *s, size_t len);

/*
 * Decodes the character that starts s[0..len), which must not be empty,
 * and stores the number of bytes it takes in *n.
 *
 * Returns its code point, a Unicode scalar value, with *n from 1 to 4.
 * For an ill-formed sequence, returns UTF8_INVALID with *n from 1 to 3: the
 * bytes that make one invalid character, so one gap (OP-22, OP-72). They
 * are the longest start of a well-formed sequence found at s, or a single
 * byte when s cannot start one (The Unicode Standard, § 3.9, "U+FFFD
 * Substitution of Maximal Subparts"). Overlong forms, surrogates and values
 * above U+10FFFF are ill-formed.
 *
 * Reads only the bytes it needs, never past len. With len 0, returns
 * UTF8_INVALID with *n 0.
 */
uint32_t utf8_decode(const char *s, size_t len, size_t *n);

/*
 * Writes cp's UTF-8 form to buf, which has room for UTF8_MAX bytes, and
 * returns its length. Returns 0, writing nothing, when cp is not a Unicode
 * scalar value: a surrogate, a value above U+10FFFF or UTF8_INVALID.
 */
size_t utf8_encode(uint32_t cp, char *buf);

/*
 * The number of terminal columns cp takes, from wcwidth: 0 (a combining
 * mark, for example), 1, or 2 (a wide East Asian character), or -1 for a
 * character that is not printable, such as a control character, a
 * surrogate or UTF8_INVALID.
 *
 * OP-71: with no UTF-8 locale, wcwidth knows only ASCII. Every character
 * from U+00A0 that it rejects then counts as 1 column, and the first one
 * raises a warning.
 */
int utf8_width(uint32_t cp);

#endif
