#ifndef FM_STILL_EXR2_STOCK_H
#define FM_STILL_EXR2_STOCK_H

#include "picture.h"
#include "x70_still_passes.h"

typedef struct {
    const FM_StillFeature *feature;
    const struct x70_still_plane *plane;
    const FM_StillShot *shot;
    bool use_workers;
    uintptr_t uncached_alias;
} FM_StillExr2Offer;

/* workers/: storage a pass's rows can use on both cores, by its look order, and
 * whether a core-1 job stopped inside a band and may still write it. */
void *FM_StillExr2Take(uint32_t order, size_t bytes, size_t alignment);
void FM_StillExr2Release(uint32_t order, const void *storage, size_t bytes);
/* fused: core 1's path took the pass (whatever became of its share). */
typedef struct {
    struct x70_still_fused traversal;
    bool fused, applied;
} FM_StillExr2Done;

bool FM_StillExr2Run(const FM_StillExr2Offer *, FM_StillExr2Done *);

#endif
