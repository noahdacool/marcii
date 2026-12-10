/*
 * arena: per-input memory. See arena.h.
 */
#include "arena.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"

/*
 * AddressSanitizer is on: GCC says so with __SANITIZE_ADDRESS__, Clang
 * through __has_feature.
 */
#if defined(__SANITIZE_ADDRESS__)
#define ARENA_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define ARENA_ASAN 1
#endif
#endif

/* Every allocation starts at a multiple of this, as malloc's do. */
#define ALIGN _Alignof(max_align_t)

#ifdef ARENA_ASAN
/*
 * AddressSanitizer's interface for marking memory as off limits and back.
 * Declared here because not every Clang installation ships its header,
 * sanitizer/asan_interface.h.
 */
void __asan_poison_memory_region(void const volatile *addr, size_t size);
void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
#define POISON(p, n) __asan_poison_memory_region((p), (n))
#define UNPOISON(p, n) __asan_unpoison_memory_region((p), (n))
/* Poisoned bytes kept after every allocation. */
#define REDZONE ALIGN
#else
#define POISON(p, n) ((void)(p), (void)(n))
#define UNPOISON(p, n) ((void)(p), (void)(n))
#define REDZONE 0
#endif

/* An ordinary chunk, header included, takes 64 KiB. */
#define CHUNK_BYTES ((size_t)64 * 1024)

struct arena_chunk {
    struct arena_chunk *next; /* the next older chunk */
    size_t size;              /* bytes of data after the header */
    size_t used;              /* bytes of data in use, redzones included */
    size_t last;              /* where the newest allocation starts */
};

/* The header, rounded up so that the data after it is aligned. */
#define HEADER \
    ((sizeof(struct arena_chunk) + ALIGN - 1) / ALIGN * ALIGN)

static unsigned char *data_of(struct arena_chunk *c)
{
    return (unsigned char *)c + HEADER;
}

static size_t round_up(size_t n)
{
    return (n + ALIGN - 1) / ALIGN * ALIGN;
}

/*
 * The bytes an allocation of size takes, its redzone included. Size 0
 * takes one byte, so that each allocation has an address of its own. A
 * size too large for any chunk is out of memory.
 */
static size_t footprint(size_t size)
{
    if (size == 0) {
        size = 1;
    }
    if (size > SIZE_MAX - HEADER - REDZONE - ALIGN) {
        diag_out_of_memory();
    }
    return size + REDZONE;
}

/* Starts a new chunk, with room for at least need bytes, as the head. */
static struct arena_chunk *add_chunk(struct arena *a, size_t need)
{
    size_t size = round_up(need);
    struct arena_chunk *c;

    if (size < CHUNK_BYTES - HEADER) {
        size = CHUNK_BYTES - HEADER;
    }
    c = malloc(HEADER + size);
    if (c == NULL) {
        diag_out_of_memory();
    }
    c->next = a->head;
    c->size = size;
    c->used = 0;
    c->last = 0;
    POISON(data_of(c), size);
    a->head = c;
    return c;
}

void arena_init(struct arena *a)
{
    a->head = NULL;
}

void *arena_alloc(struct arena *a, size_t size)
{
    size_t need = footprint(size);
    struct arena_chunk *c = a->head;
    size_t start = 0;
    unsigned char *p;

    if (c != NULL) {
        start = round_up(c->used);
    }
    if (c == NULL || start > c->size || need > c->size - start) {
        c = add_chunk(a, need);
        start = 0;
    }
    p = data_of(c) + start;
    c->last = start;
    c->used = start + need;
    UNPOISON(p, need - REDZONE);
    return p;
}

void *arena_calloc(struct arena *a, size_t count, size_t size)
{
    void *p;

    if (size != 0 && count > SIZE_MAX / size) {
        diag_out_of_memory();
    }
    p = arena_alloc(a, count * size);
    memset(p, 0, count * size);
    return p;
}

void *arena_realloc(struct arena *a, void *ptr, size_t old_size,
                    size_t new_size)
{
    struct arena_chunk *c = a->head;
    unsigned char *p = ptr;
    unsigned char *q;
    size_t need;

    if (ptr == NULL) {
        return arena_alloc(a, new_size);
    }
    need = footprint(new_size);
    old_size = footprint(old_size) - REDZONE;
    new_size = need - REDZONE;

    /* The newest allocation can change size where it is. */
    if (c != NULL && p == data_of(c) + c->last
        && need <= c->size - c->last) {
        if (new_size > old_size) {
            UNPOISON(p + old_size, new_size - old_size);
        } else if (new_size < old_size) {
            POISON(p + new_size, old_size - new_size);
        }
        c->used = c->last + need;
        return p;
    }
    q = arena_alloc(a, new_size);
    memcpy(q, p, old_size < new_size ? old_size : new_size);
    /* The old copy must not be used again. */
    POISON(p, old_size);
    return q;
}

void *arena_memdup(struct arena *a, const void *p, size_t size)
{
    void *q = arena_alloc(a, size);

    if (size > 0) {
        memcpy(q, p, size);
    }
    return q;
}

char *arena_strdup(struct arena *a, const char *s)
{
    return arena_memdup(a, s, strlen(s) + 1);
}

char *arena_strndup(struct arena *a, const char *s, size_t n)
{
    size_t len = strnlen(s, n);
    char *q = arena_alloc(a, len + 1);

    memcpy(q, s, len);
    q[len] = '\0';
    return q;
}

void arena_free(struct arena *a)
{
    struct arena_chunk *c = a->head;

    while (c != NULL) {
        struct arena_chunk *next = c->next;

        free(c);
        c = next;
    }
    a->head = NULL;
}
