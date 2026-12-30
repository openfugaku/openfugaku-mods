/* The mapping a lease must have, read from stock's translation tables. */
#include <stdint.h>
#include "../../include/target/fm_xp5_graphics_pool.h"

/* The stock MMU: the root cell names the level 1 table, whose first entry
 * names the level 2 table of 2 MiB blocks. */
extern const volatile uint64_t mmu_translation_root;
extern const volatile uint64_t mmu_level1_table[], mmu_level2_table[];

int FM_Xp5GraphicsPool_isUncached(const void *start, unsigned int bytes)
{
    const uintptr_t first = (uintptr_t)start, block_bytes = 2u << 20;
    /* A block descriptor's output address (bits 47..21) and attribute bits. */
    const uint64_t checked = ((UINT64_C(1) << 48) - block_bytes) | 0x41f;
    if (mmu_translation_root != (uintptr_t)mmu_level1_table ||
        mmu_level1_table[0] != ((uintptr_t)mmu_level2_table | 3))
        return 0;
    for (uintptr_t block = first & ~(block_bytes - 1); block < first + bytes; block += block_bytes)
        if ((mmu_level2_table[block >> 21] & checked) != (block | 0x405))
            return 0;
    return 1;
}
