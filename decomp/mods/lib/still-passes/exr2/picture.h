#ifndef FM_STILL_EXR2_PICTURE_H
#define FM_STILL_EXR2_PICTURE_H

#include "../include/fm_still_provider.h"
#include "../include/fm_still_scratch.h"
#include "../include/fm_still_rows.h"

typedef struct {
    void *(*acquire)(void *, size_t bytes, size_t alignment);
    void (*release)(void *, void *, FM_StillOutcome);
    bool (*finish)(void *, bool completed);
    bool (*run_rows)(void *, const FM_StillRowWork *);
    /* Optional: both walks of a split sequential stage (fm_still_rows.h), joined. */
    bool (*run_split)(void *, struct FM_StillSplitJob *);
} FM_StillExr2Ops;

/* EXR II's Cortex-R4 cores clean and invalidate 32-byte data cache lines. */
#define FM_STILL_EXR2_LINE 32u

typedef struct {
    const FM_StillExr2Ops *ops;
    void *context;
    uint8_t *pixels;
    size_t stride;
    uint32_t width, height;
    FM_StillRect kept; /* the offered description's kept pixels: a per_pixel stage's raster */
    FM_StillScratchSlot slots[FM_STILL_MAX_SCRATCH];
    /* Core 1's share of each recent split pass's rows, 256ths (picture.c): what the pass's last split
     * measured. A pass not listed splits at the middle. */
    struct { const FM_StillPass *pass; uint32_t share; } shares[4];
    uint32_t next_share;
    uint8_t state[256] __attribute__((aligned(32)));
} FM_StillExr2Picture;

/* The pass's scratch for `bands` walks, then `extra` bytes on their own lines at *extra_storage. With more
 * than one walk, each walk's per-band slots start and end on lines: the walks run on different cores, and a
 * line two walks shared would be written back over the other's bytes (core 1 cleans its walk's slots whole,
 * FM_StillSplitJob.owned). */
static inline void *FM_StillExr2ReserveScratch(FM_StillExr2Picture *picture, const FM_StillScratchSpec *spec,
                                               const size_t *sizes, size_t count, size_t bands,
                                               size_t extra, uint8_t **extra_storage)
{
    size_t bytes, alignment;
    if (!FM_StillPlanScratch(spec, sizes, count, bands, FM_STILL_EXR2_LINE, picture->slots, &bytes, &alignment))
        return NULL;
    if (extra) {
        bytes = (bytes + 31u) & ~(size_t)31u;
        alignment = alignment > 32u ? alignment : 32u;
    }
    uint8_t *memory = picture->ops->acquire(picture->context, bytes + extra, alignment);
    *extra_storage = memory && extra ? memory + bytes : NULL;
    return memory;
}

static inline void *FM_StillExr2State(FM_StillExr2Picture *picture, size_t bytes, size_t alignment)
{
    if (bytes > sizeof(picture->state) || alignment > __alignof__(FM_StillExr2Picture))
        return NULL;
    return picture->state;
}

/* The qualified EXR II raster uses native Y0 Y1 Cb Cr. */
static inline FM_StillReadView FM_StillExr2ReadView(const FM_StillExr2Picture *picture, FM_StillRect rect)
{
    return (FM_StillReadView){
        picture->pixels + rect.y * picture->stride + 2u * rect.x, picture->stride, rect, {0, 1, 2, 3},
    };
}

static inline FM_StillWriteView FM_StillExr2WriteView(const FM_StillExr2Picture *picture, FM_StillRect rect)
{
    return (FM_StillWriteView){
        .pixels = rect.height ? picture->pixels + rect.y * picture->stride + 2u * rect.x : NULL,
        .stride = picture->stride, .rect = rect, .packing = {0, 1, 2, 3},
    };
}

FM_StillResult FM_StillRunExr2Raster(FM_StillExr2Picture *, const FM_StillPass *,
                                   const FM_StillShot *, const FM_StillDescription *);

#endif
