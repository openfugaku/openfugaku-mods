#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The diffusion pass (fm_still_diffusion.h) in lib/mist's bounded steps, one
 * per call, so the chain's time slicing holds between them.
 *   - Lens: the X100F's 23 mm eq frames about 0.8 x the X70's 28 mm halo width: the sigmas are scaled by LENS_SCALE
 *     (config.scale, Q8), relative to the 3:2 frame's width (a 1:1 window keeps the 3:2 frame's halo size in pixels;
 *     lib/mist measures sigmas against the raster's width).
 *   - Cells: the light pass's (FM_XppStillCells), so the cell planes are the effect arena's planes. */
#include "../include/xpp_still.h"
#include "../include/xpp_still_light.h"
#include "../include/xpp_still_diffusion.h"

#define FRAME_WIDTH 6000u
#define LENS_SCALE 205u
#define MIST_EXTRACT 0u
#define MIST_COMPOSITE 5u

/* The last shot, for the checks: status 0 mist added, 1 nothing lit (the light is zero; the plane still gets the veil
 * and the gain), 2 memory or tables not ready, 4 engine refused (plane unchanged), 7 window outside the capacity (plane
 * unchanged). lit = lit cells; cell and scale = this shot's. */
volatile unsigned int mist_shots, mist_last_status, mist_last_lit, mist_cell, mist_scale, mist_steps;

typedef struct {
    struct x70_mist_tables *tables;
    const struct x70_mist_workspace *work;
    unsigned int height;
    int failure;
    bool begun, geometry_ready;
} MistShot;

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    MistShot *run = state;
    ++mist_shots;
    mist_last_lit = 0;
    mist_steps = 0;
    run->begun = true;
    run->height = description->height;
    run->tables = FM_XppDiffusionPin(shot->settings, &run->work);
    if (!run->tables) {
        mist_last_status = 2;
        return false;
    }
    return true;
}

static int geometry(MistShot *run, const struct x70_mist_raster *raster)
{
    unsigned int cell, scale, columns, rows;
    unsigned int limit = FM_XppDiffusionColumns();
    if (FM_XppStillCells(raster->width, raster->height, &cell, &scale))
        return 7;
    while ((raster->width + cell - 1u) / cell > limit)
        if ((cell += 4u) > 64u)
            return 7;
    unsigned int span = raster->height * 3u / 2u;
    if (span < raster->width)
        span = raster->width;
    if (span > FRAME_WIDTH)
        span = FRAME_WIDTH;
    scale = (LENS_SCALE * span + raster->width / 2u) / raster->width;
    mist_cell = cell;
    mist_scale = scale = scale < 64u ? 64u : scale > 512u ? 512u : scale;
    run->tables->config.reduction = cell;
    run->tables->config.scale = scale;
    if (x70_mist_cells(raster, run->tables, &columns, &rows) || columns > limit ||
        columns * rows > run->work->cells || x70_mist_begin(raster, run->tables, run->work))
        return 4;
    return 0;
}

/* The first stage sums whole cell rows; the later ones need the complete picture. */
static void observe(void *self, void *state, const FM_StillReadView *view, uint32_t height,
                    FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    MistShot *run = state;
    const struct x70_mist_raster raster = {(void *)view->pixels, view->rect.width, height, view->stride, 0};
    if (!run->geometry_ready) {
        run->geometry_ready = true;
        run->failure = geometry(run, &raster);
    }
    while (!run->failure && run->work->shot->step == MIST_EXTRACT) {
        unsigned int end = (run->work->shot->cursor + 1u) * mist_cell;
        if ((end < height ? end : height) > view->rect.height)
            break;
        if (x70_mist_step(&raster, run->tables, run->work, 1) <= 0)
            run->failure = 4;
    }
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    MistShot *run = state;
    const struct x70_mist_raster raster = {(void *)view->pixels, view->rect.width, view->rect.height, view->stride, 0};
    if (run->failure) {
        mist_last_status = run->failure;
        return FM_STILL_SKIP;
    }
    ++mist_steps;
    if (x70_mist_step(&raster, run->tables, run->work, 1) <= 0) {
        mist_last_status = 4;
        return FM_STILL_SKIP;
    }
    if (run->work->shot->step < MIST_COMPOSITE)
        return FM_STILL_AGAIN;
    if (x70_mist_composite_begin(&raster, run->tables, run->work)) {
        mist_last_status = 4;
        return FM_STILL_SKIP;
    }
    mist_last_lit = run->work->shot->lit;
    mist_last_status = mist_last_lit ? 0 : 1;
    return FM_STILL_APPLY;
}

static FM_StillProgress composite(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    MistShot *run = state;
    unsigned int frontier = view->rect.y + view->rect.height;
    if (!view->rect.height)
        return (FM_StillProgress){FM_STILL_DONE, frontier};
    unsigned int end = run->height - view->rect.y < 16u ? run->height : view->rect.y + 16u;
    if (frontier < end)
        return (FM_StillProgress){FM_STILL_WAIT, view->rect.y};
    const struct x70_mist_raster raster = {
        view->pixels - view->rect.y * view->stride, view->rect.width, run->height, view->stride, 0,
    };
    if (x70_mist_composite_rows(&raster, run->tables, run->work, view->pixels, end - view->rect.y, view->stride,
                                view->rect.y, 0)) {
        mist_last_status = 4;
        return (FM_StillProgress){FM_STILL_DONE, view->rect.y};
    }
    return (FM_StillProgress){FM_STILL_PROGRESS, end};
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    (void)outcome;
    const MistShot *run = state;
    if (run->begun)
        FM_XppDiffusionUnpin();
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_SEQUENTIAL, .run.sequential = composite}};
const FM_StillPass FM_StillDiffusionPass = {
    .state_bytes = sizeof(MistShot), .state_alignment = __alignof__(MistShot),
    .stages = stages, .stage_count = 1, .active = active,
    .prepare = prepare, .observe = observe, .settle = settle, .cleanup = cleanup,
};
