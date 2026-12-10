/*
 * utf8: UTF-8 decoding and display width. See utf8.h.
 */
#include "utf8.h"

#include <langinfo.h>
#include <locale.h>
#include <stdlib.h>
#include <wchar.h>

#include "diag.h"

/* Whether the current LC_CTYPE uses UTF-8: "UTF-8", "utf8" and so on. */
static int codeset_is_utf8(void)
{
    const char *want = "utf8";
    const char *cs = nl_langinfo(CODESET);

    if (cs == NULL) {
        return 0;
    }
    for (; *cs != '\0'; cs++) {
        char c = *cs;

        if (c == '-') {
            continue;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != *want) {
            return 0;
        }
        want++;
    }
    return *want == '\0';
}

int utf8_init_locale(void)
{
    /*
     * OP-71: "" is the user's own locale, from LC_ALL, LC_CTYPE or LANG;
     * the others are the usual names of a UTF-8 locale on Linux and macOS.
     * Only LC_CTYPE changes, so number formats and messages stay as they
     * are.
     */
    static const char *const names[] = {
        "", "C.UTF-8", "C.utf8", "en_US.UTF-8", "UTF-8",
    };
    size_t i;

    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (setlocale(LC_CTYPE, names[i]) != NULL && codeset_is_utf8()) {
            return 1;
        }
    }
    setlocale(LC_CTYPE, "C");
    return 0;
}

size_t utf8_bom_length(const char *s, size_t len)
{
    const unsigned char *p = (const unsigned char *)s;

    /* OP-22: a byte-order mark is skipped. */
    if (len >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
        return 3;
    }
    return 0;
}

uint32_t utf8_decode(const char *s, size_t len, size_t *n)
{
    const unsigned char *p = (const unsigned char *)s;
    unsigned char lead;
    unsigned char lo = 0x80; /* the range of the second byte */
    unsigned char hi = 0xBF;
    size_t need;             /* continuation bytes after the lead byte */
    size_t i;
    uint32_t cp;

    if (len == 0) {
        *n = 0;
        return UTF8_INVALID;
    }
    lead = p[0];
    if (lead < 0x80) {
        *n = 1;
        return lead;
    }
    /*
     * The well-formed sequences (The Unicode Standard, § 3.9, Table 3-7).
     * The narrower second-byte ranges after E0, ED, F0 and F4 rule out
     * overlong forms, surrogates and values above U+10FFFF.
     */
    if (lead >= 0xC2 && lead <= 0xDF) {
        need = 1;
        cp = lead & 0x1Fu;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        need = 2;
        cp = lead & 0x0Fu;
        if (lead == 0xE0) {
            lo = 0xA0;
        } else if (lead == 0xED) {
            hi = 0x9F;
        }
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        need = 3;
        cp = lead & 0x07u;
        if (lead == 0xF0) {
            lo = 0x90;
        } else if (lead == 0xF4) {
            hi = 0x8F;
        }
    } else {
        /* 80 to C1 and F5 to FF never start a character. */
        *n = 1;
        return UTF8_INVALID;
    }
    for (i = 1; i <= need; i++) {
        /*
         * OP-72: a sequence cut short, by the end of the text or by a byte
         * that cannot continue it, is one invalid character: its maximal
         * subpart, the i bytes read so far.
         */
        if (i >= len || p[i] < lo || p[i] > hi) {
            *n = i;
            return UTF8_INVALID;
        }
        cp = (cp << 6) | (p[i] & 0x3Fu);
        lo = 0x80;
        hi = 0xBF;
    }
    *n = need + 1;
    return cp;
}

size_t utf8_encode(uint32_t cp, char *buf)
{
    unsigned char *p = (unsigned char *)buf;

    if (cp < 0x80) {
        p[0] = (unsigned char)cp;
        return 1;
    }
    if (cp < 0x800) {
        p[0] = (unsigned char)(0xC0 | (cp >> 6));
        p[1] = (unsigned char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        if (cp >= 0xD800 && cp <= 0xDFFF) {
            return 0;
        }
        p[0] = (unsigned char)(0xE0 | (cp >> 12));
        p[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        p[2] = (unsigned char)(0x80 | (cp & 0x3F));
        return 3;
    }
    if (cp <= 0x10FFFF) {
        p[0] = (unsigned char)(0xF0 | (cp >> 18));
        p[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
        p[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        p[3] = (unsigned char)(0x80 | (cp & 0x3F));
        return 4;
    }
    return 0;
}

int utf8_width(uint32_t cp)
{
    int w;

    /* Not characters at all, so wcwidth is never asked about them. */
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return -1;
    }
    w = wcwidth((wchar_t)cp);
    /*
     * OP-71: without a UTF-8 locale (MB_CUR_MAX is 1 only in a single-byte
     * one), wcwidth rejects everything beyond ASCII. Count a character
     * outside the C0 and C1 control ranges as 1 column, and say so once.
     */
    if (w < 0 && cp >= 0xA0 && MB_CUR_MAX == 1) {
        diag_warn("no UTF-8 locale was found, so non-ASCII characters are "
                  "measured as 1 column wide");
        return 1;
    }
    return w;
}
