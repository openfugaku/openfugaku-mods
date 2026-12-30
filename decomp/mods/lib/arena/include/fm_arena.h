/* First-fit arena allocator over one caller-supplied buffer. Blocks carry a
 * 16-byte boundary-tag header, so every payload is 16-byte aligned and a free
 * merges with both neighbors in constant time. Not thread-safe: the caller
 * serializes every call. */
#ifndef FM_ARENA_H
#define FM_ARENA_H

#include <stddef.h>

#define FM_ARENA_ALIGN 16u

struct fm_arena {
    unsigned char *base;   /* 16-byte aligned */
    size_t size;           /* multiple of 16 */
};

/* Formats base[0, size) as one free block. Returns 0 on success, -1 when the
 * buffer is misaligned or too small. */
int FM_arena_init(struct fm_arena *arena, void *base, size_t size);

/* True when the first block header is intact: false for a buffer that was never
 * formatted or that something else overwrote after FM_arena_init. */
int FM_arena_valid(const struct fm_arena *arena);

/* Returns a 16-byte aligned block of at least bytes, or NULL when bytes is 0 or
 * no free block fits. */
void *FM_arena_allocate(struct fm_arena *arena, size_t bytes);

/* Releases a block from FM_arena_allocate. Returns 0, or -1 for a pointer that is
 * not a live block of this arena (nothing changes). */
int FM_arena_release(struct fm_arena *arena, void *block);

/* True when block lies inside the arena buffer. */
int FM_arena_contains(const struct fm_arena *arena, const void *block);

#endif
