#include <stdint.h>
#include "../../include/fm_boot_patch_cache.h"

#if defined(__arm__)

/* EXR II cores are Cortex-R5F (ARMv7-R, fujimod/catalog/soc/exr2/soc.json).
 * These CP15 cache-line and barrier operations are valid on ARMv7-R, and the
 * mod toolchain (GCC 4.6.4) assembles them for every target it builds; the
 * Cortex-R5 caches have 32-byte lines. */
static void data_sync_barrier(void)
{
    uint32_t zero = 0;
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(zero) : "memory");
}

static void instruction_sync_barrier(void)
{
    uint32_t zero = 0;
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" :: "r"(zero) : "memory");
}

static void data_cache_line_clean_invalidate(uint32_t line)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(line) : "memory");
}

static void instruction_cache_line_invalidate(uint32_t line)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 1" :: "r"(line) : "memory");
}

void fm_boot_patch_cache_maintain(unsigned int address, unsigned int length)
{
    uint32_t line;
    uint32_t end;
    if (length == 0u)
        return;
    end = address + length;
    for (line = address & ~31u; line < end; line += 32u)
        data_cache_line_clean_invalidate(line);
    data_sync_barrier();
    for (line = address & ~31u; line < end; line += 32u)
        instruction_cache_line_invalidate(line);
    data_sync_barrier();
    instruction_sync_barrier();
}

#else

void fm_boot_patch_cache_maintain(unsigned int address, unsigned int length)
{
    (void)address;
    (void)length;
}

#endif
