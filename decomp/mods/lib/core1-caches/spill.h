#ifndef FM_CORE1_CACHES_SPILL_H
#define FM_CORE1_CACHES_SPILL_H

#include "fm_caches.h"

/* The legacy BSS bounds describe only the first reservation. The startup
 * table lists every [start, end) pair, including shared, uncached storage.
 * Never walk across gaps between reservations or touch the shared alias. */
static inline void FM_Core1Caches_dropSpills(const unsigned int *range, const unsigned int *end,
                                            unsigned int uncached)
{
    if (!range || !end) return;
    for (; range != end; range += 2) {
        unsigned int start = range[0], limit = range[1];
        if (start < limit && !(start & uncached))
            FM_Caches_transfer((const void *)(unsigned long)start, limit - start,
                               FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    }
}

#endif
