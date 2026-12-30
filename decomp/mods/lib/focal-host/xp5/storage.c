#include "storage.h"

enum { UNIT = 16 };

struct block {
    uint32_t bytes; /* after the header, a multiple of UNIT */
    uint32_t used;
    uint64_t reserved;
};

static struct block *first(const struct FM_FocalHostXp5Storage *state)
{
    return (struct block *)(void *)state->arena;
}

static struct block *next(const struct FM_FocalHostXp5Storage *state, struct block *block)
{
    unsigned char *end = (unsigned char *)block + UNIT + block->bytes;
    return end < state->arena + state->use.bytes ? (struct block *)(void *)end : 0;
}

int FM_FocalHostXp5Storage_create(struct FM_FocalHostXp5Storage *state, void *arena,
                                   unsigned int bytes)
{
    if (!state)
        return -1;
    state->arena = 0;
    bytes &= ~(unsigned int)(UNIT - 1);
    if (!arena || ((uintptr_t)arena & (UNIT - 1)) || bytes < 2 * UNIT)
        return -1;
    state->arena = arena;
    state->use = (struct FM_FocalHostXp5StorageUse){.bytes = bytes};
    *first(state) = (struct block){.bytes = bytes - UNIT};
    return 0;
}

/* Cut `block` so that it ends after `bytes`; the rest becomes a free block. */
static void split(struct block *block, uint32_t bytes)
{
    if (block->bytes - bytes >= UNIT) {
        struct block *rest = (struct block *)(void *)((unsigned char *)block + UNIT + bytes);
        *rest = (struct block){.bytes = block->bytes - bytes - UNIT};
        block->bytes = bytes;
    }
}

void *FM_FocalHostXp5Storage_take(struct FM_FocalHostXp5Storage *state, unsigned int bytes,
                                   unsigned int alignment)
{
    struct block *block;
    if (!state || !state->arena)
        return 0;
    if (alignment < UNIT)
        alignment = UNIT;
    if (!bytes || bytes > state->use.bytes || alignment > 4096u || (alignment & (alignment - 1u))) {
        ++state->use.failures;
        return 0;
    }
    bytes = (bytes + UNIT - 1u) & ~(unsigned int)(UNIT - 1);
    for (block = first(state); block; block = next(state, block)) {
        const uintptr_t start = (uintptr_t)block + UNIT;
        /* An aligned block further in leaves a block of its own before it:
         * both are multiples of UNIT, so the room between holds its header. */
        const uintptr_t aligned = (start + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
        if (block->used)
            continue;
        if (aligned - start > block->bytes || block->bytes - (aligned - start) < bytes)
            continue;
        if (aligned != start) {
            split(block, (uint32_t)(aligned - start) - UNIT);
            block = next(state, block);
        }
        split(block, bytes);
        block->used = 1;
        state->use.used += block->bytes;
        if (state->use.used > state->use.peak)
            state->use.peak = state->use.used;
        ++state->use.blocks;
        return (unsigned char *)block + UNIT;
    }
    ++state->use.failures;
    return 0;
}

int FM_FocalHostXp5Storage_give(struct FM_FocalHostXp5Storage *state, void *pointer)
{
    struct block *block, *found = 0;
    if (!state || !state->arena || !pointer)
        return -1;
    for (block = first(state); block && !found; block = next(state, block))
        if ((unsigned char *)block + UNIT == (unsigned char *)pointer)
            found = block;
    if (!found || !found->used)
        return -1;
    found->used = 0;
    state->use.used -= found->bytes;
    --state->use.blocks;
    /* Join every run of free blocks. */
    for (block = first(state); block;) {
        struct block *after = next(state, block);
        if (after && !block->used && !after->used)
            block->bytes += UNIT + after->bytes;
        else
            block = after;
    }
    return 0;
}

unsigned int FM_FocalHostXp5Storage_largestFree(const struct FM_FocalHostXp5Storage *state)
{
    struct block *block;
    unsigned int largest = 0;
    if (!state || !state->arena)
        return 0;
    for (block = first(state); block; block = next(state, block))
        if (!block->used && block->bytes > largest)
            largest = block->bytes;
    return largest;
}
