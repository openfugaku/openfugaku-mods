#include "xpp_cache_va.h"

static unsigned int line_bytes(void)
{
    static unsigned int bytes;
    unsigned int ctr;
    if (!bytes) {
        __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
        bytes = 4u << ((ctr >> 16) & 0xfu); /* CTR.DminLine: log2 of words */
        if (bytes < 32u) bytes = 32u;
    }
    return bytes;
}

void xpp_cache_clean_va(const void *storage, unsigned int bytes)
{
    unsigned long step, first, last;
    if (!storage || !bytes) return;
    step = line_bytes();
    first = (unsigned long)storage & ~(step - 1u);
    last = ((unsigned long)storage + bytes - 1u) & ~(step - 1u);
    for (;; first += step) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(first) : "memory"); /* DCCMVAC */
        if (first == last) break;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

void xpp_cache_invalidate_va(const void *storage, unsigned int bytes)
{
    unsigned long step, start, end, first, last;
    if (!storage || !bytes) return;
    step = line_bytes();
    start = (unsigned long)storage;
    end = start + bytes;
    first = start & ~(step - 1u);
    last = (end - 1u) & ~(step - 1u);
    for (;; first += step) {
        if (first < start || first + step > end)
            __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(first) : "memory"); /* DCCIMVAC */
        else
            __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(first) : "memory");  /* DCIMVAC */
        if (first == last) break;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
