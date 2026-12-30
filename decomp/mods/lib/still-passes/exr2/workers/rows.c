/* Dispatch one EXR II row-local stage through the qualified plane-bands
 * handoff. The worker may retain its job and row state until it retires. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "x70mod.h"
#include "fm_capture_progress.h"
#include "../../include/fm_still_plane_rows.h"
#include "x70_core1_caches.h"
#include "fm_core_jobs.h"
#include "x70_plane_bands.h"
#include "x70_effect_arena.h"
#include "../include/x70_still_passes.h"
#include "fm_look_order.h"
#include "gen/still_passes_exr2_workers_target.generated.h"

/* The body's still-pass description (PORTING.md). */
#define PLANE_PITCH STILL_PASSES_EXR2_WORKERS_STILL_PLANE_MAX_PITCH
#define UNCACHED_ALIAS STILL_PASSES_EXR2_WORKERS_UNCACHED_ALIAS
#define LINE 32u
#define BAND_ROWS X70_EFFECT_FUSED_BAND_ROWS
#define BAND_BYTES (BAND_ROWS * PLANE_PITCH)
_Static_assert(BAND_BYTES % LINE == 0, "each band buffer is whole cache lines");
_Static_assert(2 * BAND_BYTES <= X70_EFFECT_FUSED_BYTES && X70_EFFECT_FUSED_OFFSET % LINE == 0,
               "the arena's fused slice holds the two bands");
_Static_assert(X70_EFFECT_COLOR_SPACE_TABLE_BYTES <= FM_STILL_EXR2_SPARE_SCRATCH,
               "the tables fit spare memory when the effect arena is refused");
_Static_assert(BAND_ROWS == 2u, "the copy scheme runs 2 rows a band on every body; a pass that gains from more rows "
               "asks for tiles, which only planes run in place take and need no buffer");

X70_SHARED struct FM_CoreJob x70_still_fused_core1;
X70_SHARED struct x70_plane_bands_counters x70_still_fused_counters;

/* Keep the worker's argument live if it misses the join deadline. */
static struct FM_StillRowJob active_job;

bool FM_StillExr2RowsBusy(void)
{
    return FM_CoreJobs_quarantined(&x70_still_fused_core1);
}

void *FM_StillExr2Take(uint32_t order, size_t bytes, size_t alignment)
{
    if (alignment > LINE || bytes > ~(size_t)(LINE - 1))
        return NULL;
    /* Whole lines of the owner's slice, which is whole lines itself (x70_effect_arena_layout.h). */
    bytes = (bytes + LINE - 1) & ~(size_t)(LINE - 1);
#ifdef X70_EFFECT_SMOOTH_SKIN_ALL_BYTES
    if (order == FM_LOOK_SMOOTH && bytes <= X70_EFFECT_SMOOTH_SKIN_ALL_BYTES)
        return x70_effect_arena_take(X70_EFFECT_SMOOTH_SKIN, X70_EFFECT_SMOOTH_SKIN_OFFSET, bytes);
#endif
    if (order == FM_LOOK_LOCAL_CONTRAST && bytes <= X70_EFFECT_CLARITY_BYTES)
        return x70_effect_arena_take(X70_EFFECT_CLARITY, X70_EFFECT_CLARITY_OFFSET, bytes);
    if (order == FM_LOOK_COLOR_SPACE && bytes <= X70_EFFECT_COLOR_SPACE_TABLE_BYTES)
        return x70_effect_arena_take(X70_EFFECT_COLOR_SPACE, X70_EFFECT_COLOR_SPACE_TO_SRGB_OFFSET, bytes);
    return NULL;
}

void FM_StillExr2Release(uint32_t order, const void *storage, size_t bytes)
{
    if (!FM_StillExr2RowsBusy())
        return;
    if (order == FM_LOOK_LOCAL_CONTRAST)
        x70_effect_arena_quarantine(X70_EFFECT_CLARITY, storage, bytes, &x70_still_fused_core1);
    if (order == FM_LOOK_COLOR_SPACE)
        x70_effect_arena_quarantine(X70_EFFECT_COLOR_SPACE, storage, bytes, &x70_still_fused_core1);
#ifdef X70_EFFECT_SMOOTH_SKIN_ALL_BYTES
    if (order == FM_LOOK_SMOOTH)
        x70_effect_arena_quarantine(X70_EFFECT_SMOOTH_SKIN, storage, bytes, &x70_still_fused_core1);
#endif
}

static void rows(const void *context, unsigned char *first, unsigned int count, unsigned int stride,
                 unsigned int first_row, unsigned int lane);

/* Read by core 1: uncached; buffers set after each successful take. */
X70_SHARED static struct x70_plane_bands bands = {
    &x70_still_fused_core1, &x70_still_fused_counters,
    {0, 0}, BAND_ROWS, BAND_BYTES,
    rows, &active_job, 0, 0, 1, .meet = 1
};

X70_SHARED static FM_StillRowProbe row_probe;

void FM_StillProbeRows(FM_StillRowProbe probe)
{
    row_probe = probe;
}

static void rows(const void *context, unsigned char *first, unsigned int count, unsigned int stride,
                 unsigned int first_row, unsigned int lane)
{
    const struct FM_StillRowJob *job = context;
    if (row_probe)
        row_probe(job, first, count, stride, job->first_row + first_row, lane);
    else
        job->rows(job->context, first, count, stride, job->first_row + first_row, lane);
}

FM_CORE1_CODE(rows);
FM_CORE1_DISPATCH(rows);  /* FM_StillRunRowStage's only job: stock.c row */

/* A tile as a job of its own, whose rows are the tile's: what a probe is handed. */
struct tile_rows {
    const struct FM_StillRowJob *job;
    unsigned int at, bytes;
};

static void run_tile(const void *context, unsigned char *first, unsigned int count, unsigned int stride,
                     unsigned int first_row, unsigned int lane)
{
    const struct tile_rows *t = context;
    t->job->tile(t->job->context, first, count, stride, first_row, t->at, t->bytes, lane);
}

FM_CORE1_CODE(run_tile);
FM_CORE1_DISPATCH(run_tile);  /* the job's tile: stock.c tile */

static void tile(const void *context, unsigned char *first, unsigned int count, unsigned int stride,
                 unsigned int first_row, unsigned int at, unsigned int bytes, unsigned int lane)
{
    const struct tile_rows t = {context, at, bytes};
    first_row += t.job->first_row;  /* the plane's row, as rows() */
    if (row_probe) {
        const struct FM_StillRowJob probed = {.rows = run_tile, .context = &t, .order = t.job->order};
        row_probe(&probed, first, count, stride, first_row, lane);
    } else {
        run_tile(&t, first, count, stride, first_row, lane);
    }
}

FM_CORE1_CODE(tile);
FM_CORE1_DISPATCH(tile);  /* row_probe, which runs run_tile */

#if FM_CAPTURE_PROGRESS
void FM_CaptureBandProgress(const struct x70_plane_bands *source, enum FM_CapturePhase phase)
{
    if (source == &bands)
        FM_CapturePassProgress(active_job.order, phase, source->counters->published);
}
#endif

void FM_StillRunRowStage(const struct x70_still_plane *plane, const struct FM_StillRowJob *job,
                         struct x70_still_fused *result)
{
    unsigned char *base = (unsigned char *)(plane->address & ~UNCACHED_ALIAS);
    unsigned char *first_row = base - job->left;   /* the walked rows from their starts, padding included */
    FM_CapturePassProgress(job->order, FM_PHASE_CACHE, 0);
    bool share = !FM_StillExr2RowsBusy();
    *result = (struct x70_still_fused){.status = 1};
    if (share)
        active_job = *job;
    /* Publish the job and its tables before core 1 starts (FujiMod's own
     * memory, lib/core1-caches), and retire cache lines from the previous
     * plane owner: by line, never a stock line. */
    FM_Core1Caches_drop();
    FM_StillPlaneRows_transfer(first_row, plane->height, plane->pitch, FM_CACHES_CLEAN_INVALIDATE);
    if (share) {
        unsigned char *buffers = x70_effect_arena_take(X70_EFFECT_FUSED, X70_EFFECT_FUSED_OFFSET, 2 * BAND_BYTES);
        if (buffers) {
            struct x70_plane_bands_result shared;
            bands.buffers[0] = buffers;
            bands.buffers[1] = buffers + BAND_BYTES;
            /* In place only: the copy scheme's bands stay BAND_ROWS, what its buffers hold. */
            bands.tile = tile;
            bands.tile_rows = job->tile_rows;
            bands.tile_bytes = job->tile_bytes;
            if (!x70_plane_bands_run(&bands, base, plane->pitch, plane->width * 2u, plane->height, &shared)) {
                FM_CapturePassProgress(job->order, FM_PHASE_FINISH, shared.status);
                if (x70_still_fused_core1.stalled)
                    x70_effect_arena_quarantine(X70_EFFECT_FUSED, buffers, 2 * BAND_BYTES, &x70_still_fused_core1);
                result->status = shared.status;
                result->core1_rows = shared.core1_bands * BAND_ROWS;
                return;
            }
        }
    }
    FM_CapturePassProgress(job->order, FM_PHASE_LOCAL_ROWS, 0);
    rows(job, base, plane->height, plane->pitch, 0, 0);
    FM_CapturePassProgress(job->order, FM_PHASE_CLEAN, 0);
    FM_StillPlaneRows_transfer(first_row, plane->height, plane->pitch, FM_CACHES_CLEAN);
}

static void run_begins(const struct FM_StillRunStarting *run)
{
    (void)run;
    x70_effect_arena_run_begins();
}
FM_ON(FM_StillRunStarting, run_begins);

static void run_ended(const struct FM_StillRunFinished *run)
{
    x70_effect_arena_run_ended(run->burst);
}
FM_ON(FM_StillRunFinished, run_ended);
