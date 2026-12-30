#include "pass.h"

/* The selected look and saved window are immutable once change begins. */
typedef struct {
    FM_LeaksLook look;
    FM_StillRect saved;
    uintptr_t source;
    unsigned int status;
    unsigned int tiles;
} LeakShot;

typedef struct {
    struct x70_leak_plan plan;
    struct x70_leak_field field;
} LeakWork;

/* The last shot, for tests. status: 0 applied, 2 a frame without a leak and
 * nothing else to apply, 4 the engine refused the plane, 5 no working memory.
 * tiles: how many were changed. */
volatile unsigned int light_leaks_shots, light_leaks_last_status, light_leaks_last_tiles,
    light_leaks_last_seed, light_leaks_last_blobs;

static void draw(struct x70_leak_plan *plan, const FM_LeaksLook *look, const FM_StillRect *saved, unsigned int seed)
{
#if X70_LEAK_RANDOM_MODEL
    if (look->random) {
        x70_leak_plan_draw_random(plan, seed, look->level, look->color, look->expired != 0, saved->width, saved->height);
        return;
    }
#else
    (void)saved;
#endif
    x70_leak_plan_draw(plan, seed, look->level, look->color, look->expired != 0);
}

bool FM_LightLeaksEnabled(const FM_LeaksLook *look)
{
    return ((look->level > X70_LEAK_OFF && look->level < X70_LEAK_LEVELS) || look->expired) &&
           look->color >= 0 && look->color < X70_LEAK_COLORS;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings && shot->output == FM_STILL_JPEG;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    LeakShot *run = state;
    run->look = *(const FM_LeaksLook *)shot->settings;
    if (run->look.level < 0 || run->look.level >= X70_LEAK_LEVELS)
        run->look.level = X70_LEAK_OFF;
    run->saved = desc->saved;
    run->source = shot->picture_id;
    run->status = 5;
    ++light_leaks_shots;
    light_leaks_last_tiles = 0;
    return true;
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    LeakShot *run = state;
    LeakWork *work = scratch.slots[0];
    const FM_StillRect *saved = &run->saved;
    FM_StillRect drawn = *saved;
#ifdef X70_LEAK_SMALL_SCALE
    if (run->look.small) {
        drawn.width *= X70_LEAK_SMALL_SCALE;
        drawn.height *= X70_LEAK_SMALL_SCALE;
    }
#endif
    light_leaks_last_seed = run->look.seed ? run->look.seed : FM_LightLeaksSeed(run->source);
    draw(&work->plan, &run->look, &drawn, light_leaks_last_seed);
    light_leaks_last_blobs = work->plan.blobs;
    if (!x70_leak_plan_active(&work->plan)) {
        run->status = 2;
        return FM_STILL_SKIP;
    }
    uintptr_t pixels = (uintptr_t)view->pixels + saved->y * view->stride + 2u * saved->x;
    if ((pixels & 3u) || (view->stride & 3u) || (saved->width & 1u) ||
        x70_leak_field_build(&work->plan, drawn.width, drawn.height, &work->field)) {
        run->status = 4;
        return FM_STILL_SKIP;
    }
    run->tiles = x70_leak_tiles(&work->plan, &work->field, drawn.width, drawn.height);
    run->status = 0;
    return FM_STILL_APPLY;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    const LeakShot *run = state;
    const LeakWork *work = scratch.slots[0];
    const FM_StillRect saved = run->saved;
    unsigned int first = view->rect.y > saved.y ? view->rect.y : saved.y;
    unsigned int last = view->rect.y + view->rect.height;
    if (last > saved.y + saved.height)
        last = saved.y + saved.height;
    if (last > first) {
        unsigned char *pixels = view->pixels + (first - view->rect.y) * view->stride + 2u * saved.x;
#ifdef X70_LEAK_SMALL_SCALE
        if (run->look.small) {
            x70_leak_small_rows(&work->plan, &work->field, pixels, view->stride, saved.width, first - saved.y,
                                last - first);
            return;
        }
#endif
        x70_leak_rows(&work->plan, &work->field, pixels, view->stride, saved.width, first - saved.y, last - first);
    }
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const LeakShot *run = state;
    light_leaks_last_status = outcome == FM_STILL_STOPPED ? 4 : run->status;
    light_leaks_last_tiles = outcome == FM_STILL_STOPPED ? 0 : run->tiles;
}

static const FM_StillScratchSpec work[] = {{
    sizeof(LeakWork), __alignof__(LeakWork), {FM_STILL_SETTLE, 0}, {FM_STILL_CHANGE, 0}, false,
}};
static const FM_StillStage stages[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = rows}};
const FM_StillPass FM_LightLeaksPass = {
    .state_bytes = sizeof(LeakShot), .state_alignment = __alignof__(LeakShot),
    .scratch = work, .scratch_count = 1,
    .stages = stages, .stage_count = 1, .active = active,
    .prepare = prepare, .settle = settle, .cleanup = cleanup,
    .settle_without_pixels = true,
};
