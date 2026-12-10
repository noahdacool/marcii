/*
 * Unit tests for src/utf8.c: decoding valid, invalid and truncated UTF-8,
 * the byte-order mark, encoding, the locale and display width (SPEC.md
 * § Markdown support, OP-22; OP-71, OP-72).
 */
#include <langinfo.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/*
 * Decodes from a heap copy of exactly len bytes, so that AddressSanitizer
 * reports any read past the end.
 */
static uint32_t decode_exact(const char *bytes, size_t len, size_t *n)
{
    char *copy = malloc(len > 0 ? len : 1);
    uint32_t cp;

    if (copy == NULL) {
        perror("malloc");
        exit(2);
    }
    memcpy(copy, bytes, len);
    cp = utf8_decode(copy, len, n);
    free(copy);
    return cp;
}

struct decode_case {
    const char *bytes;
    size_t len;
    uint32_t cp; /* UTF8_INVALID for an invalid character */
    size_t n;
};

/* Checks the first character of each case; one result line for all. */
static void check_decode_cases(const char *name, const struct decode_case *c,
                               size_t count)
{
    int ok = 1;
    size_t i;

    for (i = 0; i < count; i++) {
        size_t n = 99;
        uint32_t cp = decode_exact(c[i].bytes, c[i].len, &n);

        if (cp != c[i].cp || n != c[i].n) {
            if (ok) {
                unit_check(&u, 0, "%s", name);
            }
            ok = 0;
            unit_detail("case %zu: got U+%04lX in %zu bytes, want U+%04lX in "
                        "%zu bytes", i, (unsigned long)cp, n,
                        (unsigned long)c[i].cp, c[i].n);
        }
    }
    if (ok) {
        unit_check(&u, 1, "%s", name);
    }
}

#define BAD UTF8_INVALID

static void test_decode_valid(void)
{
    static const struct decode_case cases[] = {
        { "A", 1, 0x41, 1 },
        { "\x00", 1, 0x00, 1 },
        { "\x7F", 1, 0x7F, 1 },
        { "\xC2\x80", 2, 0x80, 2 },
        { "\xC3\xA9", 2, 0xE9, 2 },
        { "\xDF\xBF", 2, 0x7FF, 2 },
        { "\xE0\xA0\x80", 3, 0x800, 3 },
        { "\xE4\xB8\x80", 3, 0x4E00, 3 },
        { "\xED\x9F\xBF", 3, 0xD7FF, 3 },
        { "\xEE\x80\x80", 3, 0xE000, 3 },
        { "\xEF\xBB\xBF", 3, 0xFEFF, 3 },
        { "\xEF\xBF\xBF", 3, 0xFFFF, 3 },
        { "\xF0\x90\x80\x80", 4, 0x10000, 4 },
        { "\xF0\x9F\x98\x80", 4, 0x1F600, 4 },
        { "\xF4\x8F\xBF\xBF", 4, 0x10FFFF, 4 },
        /* Only the first character is decoded. */
        { "AB", 2, 0x41, 1 },
        { "\xC3\xA9\xC3\xA9", 4, 0xE9, 2 },
    };
    unsigned b;
    int ok = 1;

    check_decode_cases("decodes 1- to 4-byte characters, at the edges of "
                       "each length", cases, sizeof cases / sizeof cases[0]);

    for (b = 0; b < 0x80; b++) {
        char c = (char)b;
        size_t n = 0;

        if (decode_exact(&c, 1, &n) != b || n != 1) {
            ok = 0;
        }
    }
    unit_check(&u, ok, "decodes every ASCII byte, NUL included, as itself");
}

static void test_round_trip(void)
{
    uint32_t cp;
    int ok = 1;
    static const uint32_t refused[] = {
        0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0x110000, 0x7FFFFFFF, UTF8_INVALID,
    };
    size_t i;

    for (cp = 0; cp <= 0x10FFFF && ok; cp++) {
        char buf[UTF8_MAX];
        size_t len;
        size_t n = 0;

        if (cp >= 0xD800 && cp <= 0xDFFF) {
            continue;
        }
        len = utf8_encode(cp, buf);
        if (len != (cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4)
            || decode_exact(buf, len, &n) != cp || n != len) {
            ok = 0;
            unit_check(&u, 0, "every Unicode scalar value encodes and "
                              "decodes back to itself");
            unit_detail("fails at U+%04lX", (unsigned long)cp);
        }
    }
    if (ok) {
        unit_check(&u, 1, "every Unicode scalar value encodes and decodes "
                          "back to itself");
    }

    ok = 1;
    for (i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        char buf[UTF8_MAX] = { 'x', 'x', 'x', 'x' };

        if (utf8_encode(refused[i], buf) != 0 || buf[0] != 'x') {
            ok = 0;
            unit_detail("U+%04lX was encoded", (unsigned long)refused[i]);
        }
    }
    unit_check(&u, ok, "surrogates, values above U+10FFFF and UTF8_INVALID "
                       "are not encoded");
}

static void test_decode_invalid(void)
{
    static const struct decode_case bad_forms[] = {
        /* Overlong forms. */
        { "\xC0\x80", 2, BAD, 1 },
        { "\xC1\xBF", 2, BAD, 1 },
        { "\xE0\x80\x80", 3, BAD, 1 },
        { "\xE0\x9F\xBF", 3, BAD, 1 },
        { "\xF0\x80\x80\x80", 4, BAD, 1 },
        { "\xF0\x8F\xBF\xBF", 4, BAD, 1 },
        /* Surrogates, U+D800 to U+DFFF. */
        { "\xED\xA0\x80", 3, BAD, 1 },
        { "\xED\xBF\xBF", 3, BAD, 1 },
        /* Above U+10FFFF. */
        { "\xF4\x90\x80\x80", 4, BAD, 1 },
        { "\xF7\xBF\xBF\xBF", 4, BAD, 1 },
        /* A lead byte followed by a byte that cannot continue it. */
        { "\xC3\x41", 2, BAD, 1 },
        { "\xC3\xC3\xA9", 3, BAD, 1 },
        { "\xE4\xB8\x41", 3, BAD, 2 },
        { "\xE4\xB8\xE4", 3, BAD, 2 },
        { "\xF0\x9F\x98\x41", 4, BAD, 3 },
        { "\xF0\x9F\x41", 3, BAD, 2 },
    };
    static const struct decode_case truncated[] = {
        { "\xC3", 1, BAD, 1 },
        { "\xE4", 1, BAD, 1 },
        { "\xE4\xB8", 2, BAD, 2 },
        { "\xF0", 1, BAD, 1 },
        { "\xF0\x9F", 2, BAD, 2 },
        { "\xF0\x9F\x98", 3, BAD, 3 },
        { "\xF4\x8F\xBF", 3, BAD, 3 },
        { "\xED\x9F", 2, BAD, 2 },
    };
    unsigned b;
    int ok = 1;
    size_t n = 99;

    for (b = 0x80; b <= 0xFF; b++) {
        char c = (char)b;

        n = 99;
        if ((b >= 0x80 && b <= 0xC1) || b >= 0xF5) {
            /* Never the start of a character: one invalid byte. */
            if (decode_exact(&c, 1, &n) != BAD || n != 1) {
                ok = 0;
                unit_detail("byte %02X: n %zu", b, n);
            }
        }
    }
    unit_check(&u, ok, "OP-22: a byte that never starts a character (80 to "
                       "C1, F5 to FF) is one invalid byte");

    check_decode_cases("OP-22: overlong forms, surrogates, values above "
                       "U+10FFFF and broken sequences are invalid",
                       bad_forms, sizeof bad_forms / sizeof bad_forms[0]);
    check_decode_cases("OP-72: a sequence cut short by the end of the text "
                       "is one invalid character, all its bytes",
                       truncated, sizeof truncated / sizeof truncated[0]);

    n = 99;
    ok = utf8_decode("A", 0, &n) == BAD && n == 0;
    unit_check(&u, ok, "an empty text decodes as UTF8_INVALID in 0 bytes");
}

/*
 * The examples of The Unicode Standard, § 3.9, "U+FFFD Substitution of
 * Maximal Subparts", Tables 3-8 to 3-11. Each FFFD there is one invalid
 * character here, so one gap (OP-72).
 */
static void test_unicode_tables(void)
{
    static const struct {
        const char *table;
        const char *bytes;
        uint32_t want[16];
        size_t count;
    } tables[] = {
        { "3-8, non-shortest forms",
          "\xC0\xAF\xE0\x80\xBF\xF0\x81\x82\x41",
          { BAD, BAD, BAD, BAD, BAD, BAD, BAD, BAD, 0x41 }, 9 },
        { "3-9, surrogates",
          "\xED\xA0\x80\xED\xBF\xBF\xED\xAF\x41",
          { BAD, BAD, BAD, BAD, BAD, BAD, BAD, BAD, 0x41 }, 9 },
        { "3-10, other ill-formed sequences",
          "\xF4\x91\x92\x93\xFF\x41\x80\xBF\x42",
          { BAD, BAD, BAD, BAD, BAD, 0x41, BAD, BAD, 0x42 }, 9 },
        { "3-11, truncated sequences",
          "\xE1\x80\xE2\xF0\x91\x92\xF1\xBF\x41",
          { BAD, BAD, BAD, BAD, 0x41 }, 5 },
    };
    size_t t;

    for (t = 0; t < sizeof tables / sizeof tables[0]; t++) {
        const char *s = tables[t].bytes;
        size_t len = strlen(s);
        size_t count = 0;
        int ok = 1;

        while (len > 0) {
            size_t n = 0;
            uint32_t cp = decode_exact(s, len, &n);

            if (n == 0 || n > len || count >= tables[t].count
                || cp != tables[t].want[count]) {
                ok = 0;
                break;
            }
            count++;
            s += n;
            len -= n;
        }
        ok = ok && count == tables[t].count;
        unit_check(&u, ok, "OP-72: maximal subparts as in The Unicode "
                           "Standard, Table %s", tables[t].table);
    }
}

/*
 * Every text of two bytes, checked against the rule of OP-72, with the
 * prefixes of well-formed sequences taken from the encoder: a valid
 * character is decoded; otherwise the invalid character is the longest
 * prefix of a well-formed sequence found at the start, or one byte.
 */
static void test_all_two_byte_texts(void)
{
    static unsigned char lead_len[256];        /* length of a sequence */
    static unsigned char valid_pair[256][256]; /* a 2-byte prefix */
    uint32_t cp;
    unsigned a;
    unsigned b;
    int ok = 1;

    for (cp = 0; cp <= 0x10FFFF; cp++) {
        char buf[UTF8_MAX];
        size_t len = utf8_encode(cp, buf);

        if (len == 0) {
            continue;
        }
        lead_len[(unsigned char)buf[0]] = (unsigned char)len;
        if (len >= 2) {
            valid_pair[(unsigned char)buf[0]][(unsigned char)buf[1]] = 1;
        }
    }
    for (a = 0; a < 256 && ok; a++) {
        for (b = 0; b < 256 && ok; b++) {
            char text[2];
            size_t n = 0;
            uint32_t got;
            uint32_t want_cp;
            size_t want_n;

            text[0] = (char)a;
            text[1] = (char)b;
            got = decode_exact(text, 2, &n);
            if (lead_len[a] == 1) {
                want_cp = a;
                want_n = 1;
            } else if (lead_len[a] == 0 || !valid_pair[a][b]) {
                want_cp = BAD;
                want_n = 1;
            } else if (lead_len[a] == 2) {
                want_cp = ((a & 0x1Fu) << 6) | (b & 0x3Fu);
                want_n = 2;
            } else {
                want_cp = BAD; /* cut short by the end of the text */
                want_n = 2;
            }
            if (got != want_cp || n != want_n) {
                ok = 0;
                unit_check(&u, 0, "OP-72: every 2-byte text decodes by the "
                                  "maximal-subpart rule");
                unit_detail("%02X %02X: got U+%04lX in %zu bytes, "
                            "want U+%04lX in %zu", a, b, (unsigned long)got,
                            n, (unsigned long)want_cp, want_n);
            }
        }
    }
    if (ok) {
        unit_check(&u, 1, "OP-72: every 2-byte text decodes by the "
                          "maximal-subpart rule");
    }
}

static void test_bom(void)
{
    static const struct {
        const char *bytes;
        size_t len;
        size_t want;
    } cases[] = {
        { "\xEF\xBB\xBF# Title", 10, 3 },
        { "\xEF\xBB\xBF", 3, 3 },
        { "# Title", 7, 0 },
        { "\xEF\xBB", 2, 0 },
        { "\xEF\xBB\xBE", 3, 0 },
        { "\xFF\xFE#", 3, 0 },
        { "", 0, 0 },
        { "A\xEF\xBB\xBF", 4, 0 },
        /* A mark that does not fit in the text is not one. */
        { "\xEF\xBB\xBF", 2, 0 },
    };
    size_t i;
    int ok = 1;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        /* A heap copy of exactly len bytes, as in decode_exact. */
        char *copy = malloc(cases[i].len > 0 ? cases[i].len : 1);
        size_t got;

        if (copy == NULL) {
            perror("malloc");
            exit(2);
        }
        memcpy(copy, cases[i].bytes, cases[i].len);
        got = utf8_bom_length(copy, cases[i].len);
        free(copy);

        if (got != cases[i].want) {
            ok = 0;
            unit_detail("case %zu: got %zu, want %zu", i, got, cases[i].want);
        }
    }
    unit_check(&u, ok, "OP-22: a byte-order mark at the start is found, "
                       "3 bytes, and nothing else is");
}

static int codeset_is_utf8(void)
{
    const char *cs = nl_langinfo(CODESET);

    return cs != NULL
           && (strcmp(cs, "UTF-8") == 0 || strcmp(cs, "utf8") == 0);
}

static void use_only_lc_all(const char *value)
{
    unsetenv("LANG");
    unsetenv("LC_CTYPE");
    setenv("LC_ALL", value, 1);
}

static void test_locale(void)
{
    /* Names under which systems commonly provide a UTF-8 locale. */
    static const char *const names[] = {
        "C.utf8", "C.UTF-8", "en_US.utf8", "en_US.UTF-8", "en_GB.UTF-8",
        "UTF-8",
    };
    size_t i;
    int tried = 0;
    int ok = 1;

    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        const char *now;

        if (setlocale(LC_CTYPE, names[i]) == NULL || !codeset_is_utf8()) {
            continue;
        }
        tried++;
        use_only_lc_all(names[i]);
        now = utf8_init_locale() ? setlocale(LC_CTYPE, NULL) : NULL;
        if (now == NULL || strcmp(now, names[i]) != 0) {
            ok = 0;
            unit_detail("LC_ALL=%s gave LC_CTYPE %s", names[i],
                        now != NULL ? now : "(none)");
        }
    }
    if (tried == 0) {
        unit_check(&u, 0, "OP-71: the user's own UTF-8 locale is kept");
        unit_detail("no UTF-8 locale found under any of the usual names");
    } else {
        unit_check(&u, ok, "OP-71: the user's own UTF-8 locale is kept "
                           "(%d tried)", tried);
    }

    use_only_lc_all("C");
    ok = utf8_init_locale() && codeset_is_utf8();
    unit_check(&u, ok, "OP-71: under the C locale, a UTF-8 locale is used "
                       "for widths all the same");
    use_only_lc_all("POSIX");
    ok = utf8_init_locale() && codeset_is_utf8();
    unit_check(&u, ok, "OP-71: under the POSIX locale too");
}

static void check_widths(const char *name, const uint32_t *cps,
                         const int *want, size_t count)
{
    int ok = 1;
    size_t i;

    for (i = 0; i < count; i++) {
        int w = utf8_width(cps[i]);

        if (w != want[i]) {
            if (ok) {
                unit_check(&u, 0, "%s", name);
            }
            ok = 0;
            unit_detail("U+%04lX: got %d, want %d", (unsigned long)cps[i], w,
                        want[i]);
        }
    }
    if (ok) {
        unit_check(&u, 1, "%s", name);
    }
}

static void test_widths(void)
{
    /*
     * Characters on which glibc and macOS agree: Latin letters, a combining
     * mark, CJK ideographs, kana, fullwidth forms, Hangul, and the box and
     * block drawing characters that fonts use.
     */
    static const uint32_t printable[] = {
        0x41, 0x7E, 0xE9, 0x301, 0x4E00, 0x3042, 0xFF21, 0xAC00, 0x2500,
        0x2588, 0x2022, 0x00,
    };
    static const int printable_w[] = {
        1, 1, 1, 0, 2, 2, 2, 2, 1, 1, 1, 0,
    };
    static const uint32_t unprintable[] = {
        0x07, 0x1B, 0x7F, 0x85, 0x9F, 0xD800, 0xDFFF, 0x110000, UTF8_INVALID,
    };
    static const int unprintable_w[] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1,
    };

    if (!utf8_init_locale()) {
        unit_check(&u, 0, "a UTF-8 locale is available for the width tests");
        return;
    }
    check_widths("display width from wcwidth: 0 for a combining mark, 1, "
                 "2 for wide East Asian characters",
                 printable, printable_w,
                 sizeof printable / sizeof printable[0]);
    check_widths("control characters, surrogates, values above U+10FFFF and "
                 "UTF8_INVALID are not printable (-1)",
                 unprintable, unprintable_w,
                 sizeof unprintable / sizeof unprintable[0]);
}

/* Measures some characters with no UTF-8 locale, as utf8_init_locale
   leaves things when it finds none. */
static int widths_without_utf8(void *arg)
{
    static const uint32_t cps[] = {
        0x41, 0x7F, 0x85, 0xE9, 0x4E00, 0x301, 0xAC00,
    };
    size_t i;

    (void)arg;
    setlocale(LC_CTYPE, "C");
    for (i = 0; i < sizeof cps / sizeof cps[0]; i++) {
        printf("%s%d", i > 0 ? " " : "", utf8_width(cps[i]));
    }
    putchar('\n');
    return diag_finish();
}

static void test_widths_without_utf8(void)
{
    struct unit_child c;
    int ok;

    unit_run(&c, widths_without_utf8, NULL, 0);
    ok = c.status == 0 && strcmp(c.out, "1 -1 -1 1 1 1 1\n") == 0
         && strcmp(c.err, "marcii: warning: no UTF-8 locale was found, so "
                          "non-ASCII characters are measured as 1 column "
                          "wide\n") == 0;
    if (!unit_check(&u, ok, "OP-71: with no UTF-8 locale, non-ASCII "
                            "characters count 1 column, with one warning")) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("stdout", c.out);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
}

int main(void)
{
    unit_begin(&u, "utf8");
    test_decode_valid();
    test_round_trip();
    test_decode_invalid();
    test_unicode_tables();
    test_all_two_byte_texts();
    test_bom();
    test_locale();
    test_widths();
    test_widths_without_utf8();
    return unit_end(&u);
}
