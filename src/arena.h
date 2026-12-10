/*
 * arena: per-input memory (SPEC.md § Architecture, design rules: "Memory
 * for an input comes from one arena that is freed when the input ends").
 *
 * An arena hands out memory from large chunks and frees all of it at once;
 * single allocations are never freed. Running out of memory ends the run
 * through diag_out_of_memory ("marcii: out of memory", exit code 1), so no
 * function here returns NULL.
 *
 * Every allocation is aligned for any type. In AddressSanitizer builds, the
 * unused space of each chunk and a redzone after each allocation are
 * poisoned, so a read or write past the end of an allocation is caught as
 * it would be with malloc.
 *
 *     struct arena a;
 *
 *     arena_init(&a);
 *     name = arena_strdup(&a, "Standard");
 *     ...
 *     arena_free(&a);
 */
#ifndef MARCII_ARENA_H
#define MARCII_ARENA_H

#include <stddef.h>

struct arena_chunk;

/* An all-zero struct arena is an empty arena, ready for use. */
struct arena {
    struct arena_chunk *head; /* the newest chunk; older ones follow it */
};

/* Makes *a an empty arena. */
void arena_init(struct arena *a);

/*
 * Returns size bytes, uninitialized. Every call returns a new address, even
 * for size 0.
 */
void *arena_alloc(struct arena *a, size_t size);

/* Returns count * size bytes, all zero; an overflow is out of memory. */
void *arena_calloc(struct arena *a, size_t count, size_t size);

/*
 * Resizes ptr, allocated from a with old_size bytes, to new_size bytes and
 * returns its new address. The first min(old_size, new_size) bytes are
 * kept. The newest allocation grows or shrinks in place when there is room;
 * any other is copied, and the old copy must not be used again. A NULL ptr
 * makes this arena_alloc(a, new_size).
 */
void *arena_realloc(struct arena *a, void *ptr, size_t old_size,
                    size_t new_size);

/* Returns a copy of the size bytes at p. */
void *arena_memdup(struct arena *a, const void *p, size_t size);

/* Returns a copy of the string s. */
char *arena_strdup(struct arena *a, const char *s);

/*
 * Returns a copy of at most n bytes of s, stopping at a NUL byte, and always
 * NUL-terminated, as POSIX strndup.
 */
char *arena_strndup(struct arena *a, const char *s, size_t n);

/*
 * Frees everything allocated from a. The arena is then empty and can be
 * used again.
 */
void arena_free(struct arena *a);

#endif
