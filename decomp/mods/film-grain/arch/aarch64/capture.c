#include "fm_features.h"
#include "fm_hashed_grain.h"
#include "fm_look_order.h"
#include "fm_still_feature.h"
#include "fm_still_xp5_workspace.h"

FM_FEATURE("GRAIN");
volatile int FM_Grain_choice = FM_GRAIN_LOOK;

typedef struct {
    FM_GrainLook look;
    FM_StillRect saved;
} GrainShot;

static unsigned int choice(void)
{
    unsigned int value = (unsigned int)__atomic_load_n(&FM_Grain_choice, __ATOMIC_RELAXED);
    return value <= 4 ? value : 0;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->output == FM_STILL_JPEG && shot->origin == FM_STILL_CAPTURE &&
           shot->drive == FM_STILL_SINGLE && choice();
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)shot;
    (void)scratch_bytes;
    const unsigned int value = choice();
    if (!value || ((desc->saved.x | desc->saved.width) & 1u))
        return false;
    const uint64_t ticks = FM_StillXP5Ticks();
    GrainShot *run = state;
    run->saved = desc->saved;
    run->look = (FM_GrainLook){
        .seed = (uint32_t)(ticks ^ (ticks >> 32)) * 2654435761u,
        .strong = value > 2, .large = !(value & 1),
    };
    return true;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const GrainShot *run = state;
    const FM_StillRect saved = run->saved;
    uint32_t y = view->rect.y > saved.y ? view->rect.y : saved.y;
    uint32_t end = view->rect.y + view->rect.height;
    for (; y < end && y < saved.y + saved.height; ++y) {
        uint8_t *pixels = view->pixels + (y - view->rect.y) * view->stride + 2u * saved.x;
        FM_Grain_row(run->look, pixels, saved.width / 2, y - saved.y);
    }
}

static const FM_StillStage change = {.kind = FM_STILL_ROW_LOCAL, .run.rows = rows};
static const FM_StillPass pass = {
    .state_bytes = sizeof(GrainShot), .state_alignment = _Alignof(GrainShot),
    .stages = &change, .stage_count = 1,
    .active = active, .prepare = prepare,
};

FM_STILL_PASS(still, FM_FEATURE_KEY, FM_LOOK_TEXTURE, .pass = &pass);
