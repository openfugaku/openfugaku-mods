#include "capture.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_still_feature.h"
#include "fm_feature_events.h"
#include "fm_menu_events.h"
#include "fm_xlut.h"
#include "fm_xlut_slots.h"
#include "x70_settings.h"

volatile int FM_Tone_lut;

typedef struct {
    const struct FM_Xlut *table;
    unsigned int slot;
} GradeShot;

static unsigned int selection(void)
{
    return __atomic_load_n(&FM_Tone_lut, __ATOMIC_RELAXED);
}

static void select_lut(void)
{
    FM_Xlut_select(FM_FEATURE_HIDDEN() ? 0 : selection());
}

FM_ON(FM_FeaturesChanged, select_lut);
FM_ON(FM_SettingsRead, select_lut);
FM_ON(FM_MenuChanged, select_lut);

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->output == FM_STILL_JPEG && shot->origin == FM_STILL_CAPTURE &&
           shot->drive == FM_STILL_SINGLE && FM_Xlut_available(selection());
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)shot;
    (void)desc;
    (void)scratch_bytes;
    GradeShot *run = state;
    run->slot = selection();
    run->table = FM_Xlut_acquire(run->slot);
    return run->table != NULL;
}

static void grade(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const GradeShot *run = state;
    size_t width = 2u * view->rect.width;
    for (unsigned int y = 0; y < view->rect.height; ++y)
        FM_Xlut_row(run->table, view->pixels + y * view->stride, width);
}

static void release(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    (void)outcome;
    const GradeShot *run = state;
    if (run->table)
        FM_Xlut_release(run->slot);
}

static const FM_StillStage change = {.kind = FM_STILL_ROW_LOCAL, .run.rows = grade};
const FM_StillPass FM_Tone_grade = {
    .state_bytes = sizeof(GradeShot), .state_alignment = _Alignof(GradeShot),
    .stages = &change, .stage_count = 1,
    .active = active, .prepare = prepare, .cleanup = release,
};

FM_STILL_PASS(grade, FM_FEATURE_KEY, FM_LOOK_GRADE, .pass = &FM_Tone_grade);
