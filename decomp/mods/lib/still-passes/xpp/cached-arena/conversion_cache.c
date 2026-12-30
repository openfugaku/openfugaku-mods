/* See ../include/xpp_conversion_cache.h. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "../include/xpp_conversion_cache.h"
#ifdef XPP_STILL_RAW_EDITOR
#include "fm_xpp_graphics_lease.h"

extern int memory_attributes_set(unsigned int start, unsigned int bytes, unsigned int flags);
extern unsigned int *volatile xpp_l1_table_ptr;

enum { MIB = 0x100000u, CACHED_RW = 3u, UNCACHED_RW = 11u };

/* A section or supersection, VA == PA checked by the chain; Normal uncached = TEX 001, C 0, B 0. */
static int uncached(unsigned int first, unsigned int end)
{
    const unsigned int *l1 = xpp_l1_table_ptr;
    if (((unsigned int)l1 & 0x3fffu) || (unsigned int)l1 < 0x00040000u || (unsigned int)l1 >= 0x02c00000u)
        return 0;
    for (unsigned int mb = first >> 20; mb < end >> 20; ++mb) {
        const unsigned int d = l1[mb];
        if ((d & 3u) != 2u || ((d >> 12) & 7u) != 1u || (d & 0xcu))
            return 0;
    }
    return 1;
}

unsigned int FM_XppConversionCache_on(unsigned int start, unsigned int bytes, unsigned int *first)
{
    const unsigned int lo = (start + MIB - 1u) & ~(MIB - 1u), hi = (start + bytes) & ~(MIB - 1u);
    if (hi <= lo || !uncached(lo, hi))
        return 0;
    /* Its return value is not decoded: once called, the span always goes back with _off. */
    (void)memory_attributes_set(lo, hi - lo, CACHED_RW);
    *first = lo;
    return hi - lo;
}

void FM_XppConversionCache_off(unsigned int first, unsigned int bytes)
{
    if (bytes)
        (void)memory_attributes_set(first, bytes, UNCACHED_RW);
}

void *FM_XppConversionCache_reserve(unsigned int bytes, unsigned int *rounded, unsigned int *epoch)
{
    *rounded = (bytes + MIB - 1u) & ~(MIB - 1u);
    return FM_XppGraphics_reserveLease(*rounded, MIB, 1u, epoch);
}
#endif
