#include <stdint.h>
#include "../../include/fm_boot_patch_cache.h"

#if defined(__arm__)

/* Cortex-A7 (ARMv7-A), 64-byte instruction and data cache lines.
 * Select this translation unit instead of cache_arm32.c at build time. */
void fm_boot_patch_cache_maintain(unsigned int address, unsigned int length)
{
    uint32_t first = address & ~63u;
    uint32_t last;
    uint32_t line;
    uint32_t zero = 0u;
    if (length == 0u || length - 1u > UINT32_MAX - address)
        return;
    last = (address + length - 1u) & ~63u;
    line = first;
    for (;;) {
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(line) : "memory");
        if (line == last)
            break;
        line += 64u;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    line = first;
    for (;;) {
        __asm__ volatile("mcr p15, 0, %0, c7, c5, 1" :: "r"(line) : "memory");
        if (line == last)
            break;
        line += 64u;
    }
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 6" :: "r"(zero) : "memory");
    __asm__ volatile("dsb sy\n\tisb sy" ::: "memory");
}

#else

void fm_boot_patch_cache_maintain(unsigned int address, unsigned int length)
{
    (void)address;
    (void)length;
}

#endif
