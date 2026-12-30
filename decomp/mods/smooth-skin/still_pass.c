/* SMOOTH SKIN EFFECT as a lib/still-passes pass: lib/smooth-skin over the
 * saved window of a still's plane, once per capture, in a split sequential
 * stage, so the provider can give the rows above its split to core 1. The
 * shot's settings are the level (WEAK or STRONG). */
#include "x70mod.h"
#include "x70_smooth_skin.h"
#include "still_pass.h"

X70_SHARED unsigned int smooth_skin_shots, smooth_skin_last_status, smooth_skin_last_level, smooth_skin_last_width;

typedef struct {
    FM_StillRect saved;
    int level;
    unsigned int status;
} SmoothShot;

typedef struct {
    struct x70_smooth_skin_band band;
    struct x70_smooth_skin_scratch scratch;
} SmoothWork;
#if defined(XPP_TARGET) || defined(XP4_TARGET)
#include "xpp_still_request.h"
_Static_assert(sizeof(SmoothWork) <= XPP_EFFECT_ARENA_BYTES, "Smooth Skin scratch fits the still arena");
#endif

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    SmoothShot *run = state;
    run->level = *(const int *)shot->settings;
    run->saved = desc->saved;
    run->status = 0;
    ++smooth_skin_shots;
    smooth_skin_last_level = run->level;
    smooth_skin_last_width = run->saved.width;
    return true;
}

/* One walk: the saved window's rows from view->first to the view's end (lib/smooth-skin's band), a quarter row a
 * call. Rows outside the window stay as they are. Only walk 0 writes the shot state. */
static FM_StillProgress smooth(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    SmoothShot *run = state;
    const FM_StillRect saved = run->saved;
    unsigned int frontier = view->rect.y + view->rect.height, end = saved.y + saved.height;
    unsigned int first = view->first > saved.y ? view->first : saved.y, last = frontier < end ? frontier : end;
    if (frontier < end && !view->below)
        return (FM_StillProgress){FM_STILL_WAIT, view->rect.y};
    if (view->rect.y >= last || first >= last)
        return (FM_StillProgress){view->rect.height ? FM_STILL_PROGRESS : FM_STILL_DONE, frontier};
    if (view->rect.y < first)
        return (FM_StillProgress){FM_STILL_PROGRESS, first};

    struct x70_smooth_skin_band *band = &((SmoothWork *)scratch.slots[0])->band;
    struct x70_smooth_skin_scratch *rings = &((SmoothWork *)scratch.slots[0])->scratch;
    unsigned char *saved_pixels = view->pixels - (view->rect.y - saved.y) * view->stride + 2u * saved.x;
    if (view->rect.y == first) {
        unsigned int edge_rows = view->below && last < end ? end - last : 0;
        edge_rows = edge_rows < view->below_rows ? edge_rows : view->below_rows;
        if (x70_smooth_skin_start(band, saved_pixels, saved.width, saved.height, view->stride, run->level,
                                  first - saved.y, last - saved.y, edge_rows ? view->below + 2u * saved.x : NULL,
                                  2u * view->rect.width, last - saved.y, edge_rows, rings)) {
            if (!view->worker)
                run->status = 5;
            return (FM_StillProgress){FM_STILL_PROGRESS, frontier};
        }
    }

    /* The filter's rings retain the input it will need from completed rows.
     * Borrow the current view only while writing this quarter row. */
    band->data = saved_pixels;
    band->scratch = rings;
    x70_smooth_skin_rows(band);
    band->data = NULL;
    band->scratch = NULL;
    return (FM_StillProgress){FM_STILL_PROGRESS, saved.y + band->y};
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const SmoothShot *run = state;
    smooth_skin_last_status = outcome == FM_STILL_STOPPED ? 3 : outcome == FM_STILL_COMPLETED ? run->status : 7;
}

/* Each walk's band and rings: 95,904 bytes. Per-band on EXR II, where the
 * provider's bands are the two split walks. The provider of X-Processor Pro
 * and X-Processor 4 has bands of 16-row strips and its sequential runner hands
 * the stage no band, so one shared slot: a per-band slot there reserves a copy
 * per strip (260 at 4160 rows, 25 MB: far past the effect arena, lease refused,
 * pass declined) and would be NULL. */
static const FM_StillScratchSpec work[] = {{
    sizeof(SmoothWork), 32, {FM_STILL_CHANGE, 0}, {FM_STILL_CHANGE, 0},
#if defined(XPP_TARGET) || defined(XP4_TARGET)
    false,
#else
    true,
#endif
}};
static const FM_StillStage stages[] = {
    {.kind = FM_STILL_SEQUENTIAL, .margin = X70_SMOOTH_SKIN_EDGE_ROWS, .run.sequential = smooth},
};
const FM_StillPass FM_SmoothSkinStillPass = {
    .state_bytes = sizeof(SmoothShot), .state_alignment = __alignof__(SmoothShot),
    .scratch = work, .scratch_count = 1,
    .stages = stages, .stage_count = 1,
    .active = active, .prepare = prepare, .cleanup = cleanup,
};
