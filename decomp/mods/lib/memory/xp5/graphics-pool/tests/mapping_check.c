/* FM_Xp5GraphicsPool_isUncached against fake stock translation tables. */
#include <assert.h>
#include <stdint.h>

#include "../../../include/target/fm_xp5_graphics_pool.h"

#define BLOCK UINT64_C(0x200000)
#define UNCACHED UINT64_C(0x605)

volatile uint64_t mmu_translation_root, mmu_level1_table[1], mmu_level2_table[512];

static int uncached(uint64_t start, unsigned int bytes)
{
    return FM_Xp5GraphicsPool_isUncached((const void *)(uintptr_t)start, bytes);
}

int main(void)
{
    mmu_translation_root = (uintptr_t)mmu_level1_table;
    mmu_level1_table[0] = (uintptr_t)mmu_level2_table | 3;
    for (uint64_t i = 8; i < 12; ++i) mmu_level2_table[i] = i * BLOCK | UNCACHED;

    assert(uncached(8 * BLOCK, 4 * BLOCK));
    assert(uncached(9 * BLOCK - 128, 256));
    /* One byte past the last such block. */
    assert(!uncached(8 * BLOCK, 4 * BLOCK + 1));
    /* A cacheable block, and one mapped somewhere else, inside the range. */
    mmu_level2_table[10] = 10 * BLOCK | 0x601;
    assert(!uncached(8 * BLOCK, 4 * BLOCK) && uncached(8 * BLOCK, 2 * BLOCK));
    mmu_level2_table[10] = 11 * BLOCK | UNCACHED;
    assert(!uncached(10 * BLOCK, 128));
    mmu_level2_table[10] = 10 * BLOCK | UNCACHED;
    /* Other tables than the ones named. */
    mmu_level1_table[0] = 3;
    assert(!uncached(8 * BLOCK, 128));
    mmu_level1_table[0] = (uintptr_t)mmu_level2_table | 3;
    mmu_translation_root = 0;
    assert(!uncached(8 * BLOCK, 128));
    return 0;
}
