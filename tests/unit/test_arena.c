/*
 * Unit tests for src/arena.c, the per-input memory (SPEC.md § Architecture,
 * design rules: "Memory for an input comes from one arena that is freed
 * when the input ends").
 *
 * LeakSanitizer, on in the Linux debug builds, checks at exit that
 * arena_free left nothing behind.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arena.h"
#include "unit.h"

#if defined(__SANITIZE_ADDRESS__)
#define TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TEST_ASAN 1
#endif
#endif

#ifdef TEST_ASAN
/* From sanitizer/asan_interface.h, which not every Clang ships. */
int __asan_address_is_poisoned(void const volatile *addr);
#endif

static struct unit u;

static int is_aligned(const void *p)
{
    return (uintptr_t)p % _Alignof(max_align_t) == 0;
}

/* The byte pattern block i is filled with. */
static unsigned char pattern(size_t i, size_t j)
{
    return (unsigned char)(i * 31 + j * 7 + 1);
}

static void test_alloc(void)
{
    enum { COUNT = 10000 };
    static unsigned char *blocks[COUNT];
    static size_t sizes[COUNT];
    struct arena a;
    size_t i;
    size_t j;
    int aligned = 1;
    int intact = 1;
    unsigned char *big;
    unsigned char *after;
    void *z1;
    void *z2;

    arena_init(&a);
    for (i = 0; i < COUNT; i++) {
        sizes[i] = 1 + (i * 37) % 300;
        blocks[i] = arena_alloc(&a, sizes[i]);
        aligned = aligned && blocks[i] != NULL && is_aligned(blocks[i]);
        for (j = 0; j < sizes[i]; j++) {
            blocks[i][j] = pattern(i, j);
        }
    }
    for (i = 0; i < COUNT && intact; i++) {
        for (j = 0; j < sizes[i]; j++) {
            if (blocks[i][j] != pattern(i, j)) {
                intact = 0;
                unit_detail("block %zu, byte %zu changed", i, j);
                break;
            }
        }
    }
    unit_check(&u, aligned, "every allocation is aligned for any type");
    unit_check(&u, intact, "10000 allocations over many chunks keep their "
                           "contents: none overlaps another");

    big = arena_alloc(&a, 200000);
    memset(big, 0x5A, 200000);
    after = arena_alloc(&a, 16);
    memset(after, 0xA5, 16);
    unit_check(&u, is_aligned(big) && big[0] == 0x5A && big[199999] == 0x5A
                       && after[0] == 0xA5 && after[15] == 0xA5,
               "an allocation larger than a chunk works, and so do the "
               "ones after it");

    z1 = arena_alloc(&a, 0);
    z2 = arena_alloc(&a, 0);
    unit_check(&u, z1 != NULL && z2 != NULL && z1 != z2,
               "allocations of size 0 get addresses of their own");
    arena_free(&a);
}

static void test_calloc(void)
{
    struct arena a;
    unsigned char *p;
    size_t i;
    int zero = 1;

    arena_init(&a);
    p = arena_alloc(&a, 4096);
    memset(p, 0xFF, 4096);
    arena_free(&a);

    p = arena_calloc(&a, 1024, 4);
    for (i = 0; i < 4096; i++) {
        zero = zero && p[i] == 0;
    }
    p = arena_calloc(&a, 3, 200000);
    for (i = 0; i < 600000; i++) {
        zero = zero && p[i] == 0;
    }
    unit_check(&u, zero && is_aligned(p),
               "arena_calloc returns zeroed memory");
    arena_free(&a);
}

static void test_copies(void)
{
    struct arena a;
    static const char bytes[] = { 'a', '\0', 'b', '\xFF' };
    const char *s;
    char *d;

    arena_init(&a);
    s = "h\xC3\xA9llo";
    d = arena_strdup(&a, s);
    unit_check(&u, d != s && strcmp(d, s) == 0, "arena_strdup copies a "
                                                 "string");

    unit_check(&u, strcmp(arena_strndup(&a, "abcdef", 3), "abc") == 0
                       && strcmp(arena_strndup(&a, "ab", 10), "ab") == 0
                       && strcmp(arena_strndup(&a, "a\0b", 3), "a") == 0
                       && strcmp(arena_strndup(&a, "abc", 0), "") == 0,
               "arena_strndup copies at most n bytes, stops at NUL and "
               "always ends with NUL");

    d = arena_memdup(&a, bytes, sizeof bytes);
    unit_check(&u, memcmp(d, bytes, sizeof bytes) == 0,
               "arena_memdup copies bytes, NUL included");
    unit_check(&u, arena_memdup(&a, bytes, 0) != NULL,
               "arena_memdup of 0 bytes returns an address");
    arena_free(&a);
}

static void test_realloc(void)
{
    struct arena a;
    unsigned char *p;
    unsigned char *q;
    int *list = NULL;
    size_t cap = 0;
    size_t len;
    size_t i;
    int ok;

    arena_init(&a);
    p = arena_alloc(&a, 16);
    memset(p, 0x11, 16);
    q = arena_realloc(&a, p, 16, 64);
    memset(q + 16, 0x22, 48);
    unit_check(&u, q == p && q[15] == 0x11 && q[16] == 0x22,
               "arena_realloc grows the newest allocation in place");
    q = arena_realloc(&a, q, 64, 8);
    unit_check(&u, q == p && q[0] == 0x11 && q[7] == 0x11,
               "arena_realloc shrinks the newest allocation in place");

    p = arena_alloc(&a, 16);
    memset(p, 0x33, 16);
    (void)arena_alloc(&a, 8);
    q = arena_realloc(&a, p, 16, 32);
    unit_check(&u, q != p && is_aligned(q) && q[0] == 0x33 && q[15] == 0x33,
               "arena_realloc copies an allocation that is not the newest");

    p = arena_alloc(&a, 100);
    memset(p, 0x44, 100);
    q = arena_realloc(&a, p, 100, 300000);
    q[299999] = 0x55;
    unit_check(&u, q != p && q[0] == 0x44 && q[99] == 0x44,
               "arena_realloc moves an allocation that outgrows its chunk");

    q = arena_realloc(&a, NULL, 0, 10);
    memset(q, 0, 10);
    unit_check(&u, q != NULL && is_aligned(q),
               "arena_realloc of NULL allocates");

    /* A growing array, the way the parser and layout will use one. */
    for (len = 0; len < 100000; len++) {
        if (len == cap) {
            size_t new_cap = cap == 0 ? 4 : cap * 2;

            list = arena_realloc(&a, list, cap * sizeof *list,
                                 new_cap * sizeof *list);
            cap = new_cap;
        }
        list[len] = (int)len;
        if (len % 1000 == 0) {
            (void)arena_strdup(&a, "something else in between");
        }
    }
    ok = 1;
    for (i = 0; i < len; i++) {
        ok = ok && list[i] == (int)i;
    }
    unit_check(&u, ok, "an array grown with arena_realloc keeps its "
                       "contents");
    arena_free(&a);
}

static void test_free(void)
{
    struct arena a;
    struct arena zero = { 0 };
    char *s;

    arena_init(&a);
    arena_free(&a);
    s = arena_strdup(&a, "first input");
    (void)arena_alloc(&a, 100000);
    arena_free(&a);
    unit_check(&u, a.head == NULL, "arena_free empties the arena");
    s = arena_strdup(&a, "second input");
    unit_check(&u, strcmp(s, "second input") == 0,
               "an arena can be used again after arena_free");
    arena_free(&a);
    arena_free(&a);

    s = arena_strdup(&zero, "zero");
    unit_check(&u, strcmp(s, "zero") == 0,
               "an all-zero struct arena is an empty arena");
    arena_free(&zero);
}

static int alloc_too_big(void *arg)
{
    struct arena a;

    (void)arg;
    arena_init(&a);
    (void)arena_alloc(&a, SIZE_MAX - 8);
    return 99;
}

static int calloc_overflow(void *arg)
{
    struct arena a;

    (void)arg;
    arena_init(&a);
    (void)arena_calloc(&a, SIZE_MAX / 2, 3);
    return 99;
}

static int realloc_too_big(void *arg)
{
    struct arena a;
    void *p;

    (void)arg;
    arena_init(&a);
    p = arena_alloc(&a, 10);
    (void)arena_realloc(&a, p, 10, SIZE_MAX);
    return 99;
}

static void expect_out_of_memory(const char *name, int (*fn)(void *))
{
    struct unit_child c;
    int ok;

    unit_run(&c, fn, NULL, 0);
    ok = c.status == 1 && strcmp(c.out, "") == 0
         && strcmp(c.err, "marcii: out of memory\n") == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
}

static void test_out_of_memory(void)
{
    expect_out_of_memory("a size no chunk can hold is out of memory: "
                         "message, exit code 1",
                         alloc_too_big);
    expect_out_of_memory("arena_calloc: a count * size that overflows is "
                         "out of memory",
                         calloc_overflow);
    expect_out_of_memory("arena_realloc: a size no chunk can hold is out of "
                         "memory",
                         realloc_too_big);
}

static void test_poisoning(void)
{
    static const char *const name =
        "AddressSanitizer sees past the end of an allocation, unused chunk "
        "space and old copies";
#ifdef TEST_ASAN
    enum { COUNT = 64 };
    unsigned char *blocks[COUNT + 1];
    struct arena a;
    unsigned char *p;
    unsigned char *q;
    size_t size;
    int ok = 1;

    arena_init(&a);
    /* Block i has i bytes; each is checked once the next one exists. */
    for (size = 1; size <= COUNT; size++) {
        blocks[size] = arena_alloc(&a, size);
    }
    for (size = 1; size <= COUNT; size++) {
        p = blocks[size];
        ok = ok && !__asan_address_is_poisoned(p)
             && !__asan_address_is_poisoned(p + size - 1)
             && __asan_address_is_poisoned(p + size);
    }
    /* The rest of the newest chunk is unused. */
    p = blocks[COUNT];
    ok = ok && __asan_address_is_poisoned(p + COUNT + 1000);

    p = arena_alloc(&a, 24);
    q = arena_realloc(&a, p, 24, 40);
    ok = ok && q == p && !__asan_address_is_poisoned(q + 39)
         && __asan_address_is_poisoned(q + 40);
    q = arena_realloc(&a, q, 40, 10);
    ok = ok && !__asan_address_is_poisoned(q + 9)
         && __asan_address_is_poisoned(q + 10);
    (void)arena_alloc(&a, 1);
    q = arena_realloc(&a, p, 10, 20);
    ok = ok && q != p && __asan_address_is_poisoned(p);
    unit_check(&u, ok, "%s", name);
    arena_free(&a);
#else
    unit_skip(&u, name, "not an AddressSanitizer build");
#endif
}

int main(void)
{
    unit_begin(&u, "arena");
    test_alloc();
    test_calloc();
    test_copies();
    test_realloc();
    test_free();
    test_out_of_memory();
    test_poisoning();
    return unit_end(&u);
}
