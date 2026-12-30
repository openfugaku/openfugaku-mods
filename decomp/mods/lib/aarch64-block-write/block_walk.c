/* The stage-1 walk with 4 KiB pages: pure, so the host checks it on tables of
 * its own. */
#include <stdint.h>

#include "fm_block_write.h"

#define TYPE_MASK 3ull
#define CONTIGUOUS (1ull << 52)
#define OUTPUT 0x0000fffffffff000ull

int fm_block_walk(unsigned long long root, unsigned int bits, unsigned long long va,
                  fm_block_table_fn table, struct fm_block_entry *entry)
{
    if (bits <= 12 || bits > 48 || va >> bits)
        return FM_BLOCK_WALK_OUTSIDE;
    /* Each level resolves nine bits above the page offset; the first one used
     * may resolve fewer. */
    unsigned int level = 4 - (bits - 12 + 8) / 9;
    unsigned int shift = 12 + 9 * (3 - level);
    unsigned long long entries = 1ull << (bits - shift);
    unsigned long long base = root & 0x0000ffffffffffffull & ~(entries * 8 - 1);
    for (;; ++level, shift -= 9) {
        volatile unsigned long long *slots = table(base);
        if (!slots)
            return FM_BLOCK_WALK_NO_TABLE;
        volatile unsigned long long *slot = slots + ((va >> shift) & (entries - 1));
        unsigned long long descriptor = *slot, type = descriptor & TYPE_MASK;
        if (level < 3 && type == 3) {
            base = descriptor & OUTPUT;
            entries = 512;
            continue;
        }
        if (type != (level == 3 ? 3ull : 1ull) || !level)
            return FM_BLOCK_WALK_UNMAPPED;
        *entry = (struct fm_block_entry){slot, descriptor, va, level};
        return 0;
    }
}

unsigned int fm_block_group(const struct fm_block_entry *entry, struct fm_block_entry *group)
{
    if (!(entry->expected & CONTIGUOUS)) {
        group[0] = *entry;
        return 1;
    }
    unsigned int shift = 12 + 9 * (3 - entry->level);
    unsigned long long first = (unsigned long long)(uintptr_t)entry->descriptor & ~(FM_BLOCK_GROUP * 8ull - 1);
    unsigned long long span = (unsigned long long)FM_BLOCK_GROUP << shift;
    for (unsigned int i = 0; i < FM_BLOCK_GROUP; ++i) {
        volatile unsigned long long *slot = (volatile unsigned long long *)(uintptr_t)(first + 8ull * i);
        group[i] = (struct fm_block_entry){slot, *slot, (entry->va & ~(span - 1)) + ((unsigned long long)i << shift),
                                           entry->level};
    }
    return FM_BLOCK_GROUP;
}
