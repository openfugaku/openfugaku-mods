#include "fm_arena.h"

#include <stdint.h>

/* Block layout: [header 16 bytes][payload]. size counts header and payload and is a
 * multiple of 16. prev_size is the size of the physically previous block, 0 for the
 * first. used marks an allocated block. */
struct block {
    uint32_t size;
    uint32_t prev_size;
    uint32_t used;
    uint32_t magic;
};

#define HEADER ((size_t)sizeof(struct block))
#define MAGIC 0x41524e41u

_Static_assert(sizeof(struct block) == FM_ARENA_ALIGN, "header keeps payloads aligned");

static struct block *at(const struct fm_arena *a, size_t offset)
{
    return (struct block *)(a->base + offset);
}

static int has_next(const struct fm_arena *a, const struct block *b)
{
    return (size_t)((const unsigned char *)b - a->base) + b->size < a->size;
}

int FM_arena_init(struct fm_arena *arena, void *base, size_t size)
{
    struct block *first;
    if (((uintptr_t)base & (FM_ARENA_ALIGN - 1)) || size < 2 * HEADER || size > 0xffffffffu)
        return -1;
    size &= ~(size_t)(FM_ARENA_ALIGN - 1);
    arena->base = base;
    arena->size = size;
    first = at(arena, 0);
    first->size = (uint32_t)size;
    first->prev_size = 0;
    first->used = 0;
    first->magic = MAGIC;
    return 0;
}

int FM_arena_valid(const struct fm_arena *arena)
{
    const struct block *first = at(arena, 0);
    return first->magic == MAGIC && first->size >= HEADER && first->size <= arena->size;
}

void *FM_arena_allocate(struct fm_arena *arena, size_t bytes)
{
    size_t need, offset = 0;
    if (bytes == 0 || bytes > arena->size)
        return 0;
    need = (bytes + HEADER + FM_ARENA_ALIGN - 1) & ~(size_t)(FM_ARENA_ALIGN - 1);
    while (offset < arena->size) {
        struct block *b = at(arena, offset);
        if (!b->used && b->size >= need) {
            if (b->size - need >= 2 * HEADER) {
                struct block *rest = at(arena, offset + need);
                rest->size = b->size - (uint32_t)need;
                rest->prev_size = (uint32_t)need;
                rest->used = 0;
                rest->magic = MAGIC;
                b->size = (uint32_t)need;
                if (has_next(arena, rest))
                    at(arena, offset + need + rest->size)->prev_size = rest->size;
            }
            b->used = 1;
            return (unsigned char *)b + HEADER;
        }
        offset += b->size;
    }
    return 0;
}

int FM_arena_contains(const struct fm_arena *arena, const void *block)
{
    const unsigned char *p = block;
    return p >= arena->base + HEADER && p < arena->base + arena->size;
}

int FM_arena_release(struct fm_arena *arena, void *block)
{
    struct block *b;
    size_t offset;
    if (!FM_arena_contains(arena, block) || ((uintptr_t)block & (FM_ARENA_ALIGN - 1)))
        return -1;
    b = (struct block *)((unsigned char *)block - HEADER);
    if (b->magic != MAGIC || !b->used)
        return -1;
    offset = (size_t)((unsigned char *)b - arena->base);
    b->used = 0;
    if (has_next(arena, b)) {
        struct block *next = at(arena, offset + b->size);
        if (!next->used) {
            b->size += next->size;
            next->magic = 0;
        }
    }
    if (b->prev_size) {
        struct block *prev = at(arena, offset - b->prev_size);
        if (!prev->used) {
            prev->size += b->size;
            b->magic = 0;
            b = prev;
        }
    }
    if (has_next(arena, b))
        at(arena, (size_t)((unsigned char *)b - arena->base) + b->size)->prev_size = b->size;
    return 0;
}
