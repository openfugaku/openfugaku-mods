#ifndef FM_STILL_PASSES_SCRATCH_H
#define FM_STILL_PASSES_SCRATCH_H

#include "fm_still_passes.h"

typedef struct {
    size_t offset, bytes;
    bool per_band;
} FM_StillScratchSlot;

/* A provider can reuse storage after the last inclusive step of a slot. */
static inline uint32_t FM_StillScratchPoint(FM_StillStep step)
{
    return step.phase == FM_STILL_CHANGE ? 2u + step.stage : (uint32_t)step.phase;
}

static inline bool FM_StillScratchOverlaps(const FM_StillScratchSpec *a, const FM_StillScratchSpec *b)
{
    return FM_StillScratchPoint(a->first) <= FM_StillScratchPoint(b->last) && FM_StillScratchPoint(b->first) <= FM_StillScratchPoint(a->last);
}

/* band_alignment: the least alignment of a per-band slot when there is more than one band (a cache line when
 * bands run on different cores, so no two bands share one; 1 otherwise). */
static inline bool FM_StillPlanScratch(const FM_StillScratchSpec *spec, const size_t *sizes,
                                      size_t count, size_t bands, size_t band_alignment, FM_StillScratchSlot *slots,
                                      size_t *bytes_out, size_t *alignment_out)
{
    size_t total = 0, alignment = 1;
    for (size_t i = 0; i < count; ++i) {
        slots[i] = (FM_StillScratchSlot){0};
        if (!sizes[i])
            continue;
        size_t align = spec[i].alignment;
        if (spec[i].per_band && bands > 1 && align < band_alignment)
            align = band_alignment;
        size_t offset = 0, padding = align - 1;
        if (sizes[i] > SIZE_MAX - padding)
            return false;
        size_t bytes = (sizes[i] + padding) & ~padding;
        size_t instances = 1;
        if (spec[i].per_band)
            instances = bands;
        if (bytes > SIZE_MAX / instances)
            return false;
        size_t extent = bytes * instances;
        for (size_t j = 0; j < i; ++j) {
            const FM_StillScratchSlot *other = &slots[j];
            if (other->bytes && FM_StillScratchOverlaps(&spec[i], &spec[j])) {
                size_t end = other->offset + other->bytes * (other->per_band ? bands : (size_t)1);
                if (end > offset)
                    offset = end;
            }
        }
        if (offset > SIZE_MAX - padding)
            return false;
        offset = (offset + padding) & ~padding;
        if (extent > SIZE_MAX - offset)
            return false;
        slots[i] = (FM_StillScratchSlot){offset, bytes, spec[i].per_band};
        if (offset + extent > total)
            total = offset + extent;
        if (align > alignment)
            alignment = align;
    }
    *bytes_out = total;
    *alignment_out = alignment;
    return true;
}

#endif
