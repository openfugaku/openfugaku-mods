#include "fm_capture_progress.h"
#include "stock.h"
#include "still_capture.h"
#include "../include/fm_still_plane_rows.h"
#include "fm_mod_declarations.h"
#include "x70_spare_memory.h"

/* A pass's scratch comes from the effect arena's slice for its order (workers/rows.c FM_StillExr2Take: SMOOTH
 * SKIN, CLARITY, COLOR SPACE), and from spare memory when the arena has no slice for it (LIGHT LEAKS, 10,196 bytes)
 * or refuses the slice (arena not reserved, or a stalled core-1 owner still quarantines it). Spare memory is planned
 * for COLOR SPACE's tables, the largest a picture cannot do without: skipped, an X100VI film's JPEG keeps Adobe RGB
 * codes under an sRGB tag. SMOOTH SKIN and CLARITY ask for up to 377,216 bytes, more than the plan, so a refused
 * arena skips them and they report their working memory refused. At most one scratch is held: the live one, or one
 * quarantined while core 1 runs. */
FM_MEMORY_PLAN(spare_scratch, "still-passes/scratch", FM_PLAN_FEATURE, FM_PLAN_SHOT, "still-pass",
               FM_PLAN_CACHED, FM_STILL_EXR2_SPARE_SCRATCH, 32, 1);

typedef struct {
    const FM_StillExr2Offer *offer;
    size_t lease_bytes;
    bool fused;
    bool spare;
} StockOffer;

/* Retained until an isolated copy worker retires. Settings and the ordinary
 * provider context are CPU0-only. The row binding holds plain values. */
static FM_StillExr2Picture picture;
static FM_StillRowWork fused_work FM_CROSS_CORE;
FM_CORE1_INPUT(fused_work, FM_StillRunRowStage);  /* row reads it on core 1 */
static void *quarantined_scratch;
static struct x70_still_fused traversal;

static void *acquire(void *context, size_t bytes, size_t alignment)
{
    StockOffer *offer = context;
    offer->lease_bytes = bytes;
    void *arena = FM_StillExr2Take(offer->offer->feature->order, bytes, alignment);
    if (arena)
        return arena;
    if (quarantined_scratch)            /* core 1 still runs on the one scratch */
        return NULL;
    offer->spare = true;
    return alignment <= 32 ? FM_PLAN_RESERVE(spare_scratch, bytes) : NULL;
}

static void release(void *context, void *memory, FM_StillOutcome outcome)
{
    StockOffer *offer = context;
    (void)outcome;
    if (offer->spare) {
        if (offer->fused && FM_StillExr2RowsBusy())
            quarantined_scratch = memory;
        else
            x70_spare_memory_release(memory);
    } else if (offer->fused) {
        FM_StillExr2Release(offer->offer->feature->order, memory, offer->lease_bytes);
    }
}

static bool finish(void *context, bool completed)
{
    const StockOffer *offer = context;
    if (!offer->fused)
        FM_StillPlaneRows_transfer(picture.pixels, picture.height, picture.stride, FM_CACHES_CLEAN);
    return completed;
}

/* Core 1's bands and tiles both run the stage here, the one place it is called through its pointer. */
static __attribute__((noinline)) void run_view(const FM_StillWriteView *view)
{
    FM_StillApplyRows(&fused_work, view);
}
FM_CORE1_DISPATCH(run_view);  /* a row-local still stage's rows */

static void row(const void *context, unsigned char *pixels, unsigned int count, unsigned int stride,
                unsigned int first, unsigned int lane)
{
    (void)context;
    const FM_StillWriteView view = {
        pixels, stride, {fused_work.rect.x, first, fused_work.rect.width, count}, {0, 1, 2, 3}, lane,
    };
    run_view(&view);
}
FM_CORE1_CALLBACK(row, x70_plane_bands_job);  /* each stock worker's band, on core 1: workers/rows.c bands.rows */

static void tile(const void *context, unsigned char *pixels, unsigned int count, unsigned int stride,
                 unsigned int first, unsigned int at, unsigned int bytes, unsigned int lane)
{
    (void)context;
    const FM_StillWriteView view = {pixels, stride, {fused_work.rect.x + at / 2u, first, bytes / 2u, count}, {0, 1, 2, 3}, lane};
    run_view(&view);
}
FM_CORE1_CALLBACK(tile, x70_plane_bands_job);  /* the same for a tile: workers/rows.c bands.tile */

static bool run_rows(void *context, const FM_StillRowWork *work)
{
    StockOffer *offer = context;
    const FM_StillRect rect = work->rect;
    if (!rect.width || !rect.height)
        return true;
    if (offer->offer->use_workers) {
        /* Both cores walk only the requested rows and columns of the plane. */
        struct x70_still_plane walked = *offer->offer->plane;
        const unsigned int left = 2u * rect.x;
        walked.address += rect.y * walked.pitch + left;
        walked.width = rect.width;
        walked.height = rect.height;
        fused_work = *work;
        const struct FM_StillRowJob job = {row, &picture, offer->offer->feature->order,
                                           tile, work->tile.rows, 2u * work->tile.width, rect.y, left};
        offer->fused = true;
        /* Status 3, core 1 stopped inside a band, withholds the still: FM_StillRejectEncode. */
        FM_StillRunRowStage(&walked, &job, &traversal);
        return traversal.status != 3;
    }
    const FM_StillWriteView view = FM_StillExr2WriteView(&picture, rect);
    FM_StillApplyRows(work, &view);
    return true;
}

static bool run_split(void *context, struct FM_StillSplitJob *job)
{
    StockOffer *offer = context;
    offer->fused = true;
    /* Status 3, core 1 stopped inside its walk, withholds the still: FM_StillRejectEncode. */
    traversal.status = FM_StillRunSplitStage(picture.pixels, picture.stride, 2u * picture.width, job,
                                                 &traversal.core1_rows);
    return traversal.status != 3;
}

bool FM_StillExr2Run(const FM_StillExr2Offer *offer, FM_StillExr2Done *done)
{
    static const FM_StillExr2Ops operations = {
        .acquire = acquire, .release = release, .finish = finish, .run_rows = run_rows,
    };
    static const FM_StillExr2Ops split_operations = {
        .acquire = acquire, .release = release, .finish = finish, .run_rows = run_rows, .run_split = run_split,
    };
    const struct x70_still_plane *plane = offer->plane;
    StockOffer current = {.offer = offer};
    traversal = (struct x70_still_fused){.status = 1};
    FM_StillResult result = FM_STILL_UNCHANGED;
    bool busy = FM_StillExr2RowsBusy();
    if (!busy && quarantined_scratch) {
        x70_spare_memory_release(quarantined_scratch);
        quarantined_scratch = NULL;
    }
    const bool run = !plane->repeat && offer->shot->settings && !busy;
    if (run) {
        picture.ops = offer->use_workers ? &split_operations : &operations;
        picture.context = &current;
        picture.pixels = (void *)((uintptr_t)plane->address & ~offer->uncached_alias);
        picture.stride = plane->pitch;
        picture.width = plane->width;
        picture.height = plane->height;

        FM_StillDescription description = {
            plane->width, plane->height,
            {plane->window_x, plane->window_y, plane->window_width, plane->window_height},
            plane->saved_scale_q12,
            {plane->kept_x, plane->kept_y, plane->kept_width, plane->kept_height},
        };
        FM_CapturePassProgress(offer->feature->order, FM_PHASE_PREPARE, 0);
        result = FM_StillRunExr2Raster(&picture, offer->feature->pass, offer->shot, &description);
    }
    *done = (FM_StillExr2Done){traversal, current.fused, result == FM_STILL_APPLIED};
    if (run)
        FM_CaptureBoundaryReached(FM_CAPTURE_PASS_DONE);
    return result != FM_STILL_WITHHELD;
}
