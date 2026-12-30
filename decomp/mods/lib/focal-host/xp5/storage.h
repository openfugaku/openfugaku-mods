#ifndef FM_FOCAL_HOST_XP5_STORAGE_H
#define FM_FOCAL_HOST_XP5_STORAGE_H

/* The portable half of the host's storage on X-Processor 5: every buffer
 * the host reserves and every block the toolkit allocates comes from one
 * arena the platform half owns, and is counted, so a check can tell that
 * closing a page gave everything back.
 *
 * The arena is a row of blocks, each a 16-byte header and its bytes; a
 * request takes the first free block that fits and a return joins free
 * neighbors. A page holds a few dozen blocks, so both walk the row. Every
 * block is 16-byte aligned, as the display's pictures need. */

#include <stdint.h>

/* What the arena holds now and held at most. */
struct FM_FocalHostXp5StorageUse {
    uint32_t bytes;    /* the arena */
    uint32_t used;     /* bytes of live blocks, without their headers */
    uint32_t peak;     /* the most `used` has been */
    uint32_t blocks;   /* live blocks */
    uint32_t failures; /* requests that got nothing */
};

struct FM_FocalHostXp5Storage {
    unsigned char *arena;
    struct FM_FocalHostXp5StorageUse use;
};

/* Manage `bytes` bytes at `arena` (16-byte aligned). 0, or -1 when the
 * arena is misaligned or too small to hold a block. */
int FM_FocalHostXp5Storage_create(struct FM_FocalHostXp5Storage *state, void *arena,
                                   unsigned int bytes);
/* A block of `bytes` bytes aligned to `alignment` (a power of two up to
 * 4096; 16 at least), or 0. */
void *FM_FocalHostXp5Storage_take(struct FM_FocalHostXp5Storage *state, unsigned int bytes,
                                   unsigned int alignment);
/* Return a block FM_FocalHostXp5Storage_take gave. 0, or -1 for a pointer
 * that is not a live block's. */
int FM_FocalHostXp5Storage_give(struct FM_FocalHostXp5Storage *state, void *block);
/* The largest request an empty alignment-16 take could serve now. */
unsigned int FM_FocalHostXp5Storage_largestFree(const struct FM_FocalHostXp5Storage *state);

#endif
