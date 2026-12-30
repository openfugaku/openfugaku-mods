#include "pass.h"
#include "x70mod.h"
#include "xpp_still.h"
#include "fm_look_order.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

/* Built for each photo; one runs at a time. */
static struct x70_tone_tables tables X70_DATA_REGION_LATE(tone_tables) __attribute__((aligned(64)));

/* status: 0 applied, 8 the settings change no pixel of this photo. */
volatile unsigned int tone_effects_shots, tone_effects_last_status, tone_effects_last_applied,
    tone_effects_last_f_number, tone_effects_last_mono;

static const void *latch(const FM_StillShot *shot)
{
    static FM_ToneShot look;
    return FM_ToneReadShot(shot->origin, &look) && x70_tone_active(&look.settings, look.mono) ? &look : NULL;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings && shot->drive == FM_STILL_SINGLE;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    const FM_ToneShot *look = shot->settings;
    const struct x70_tone_settings *settings = &look->settings;
    (void)state;
    ++tone_effects_shots;
    tone_effects_last_mono = (unsigned int)look->mono;
    tone_effects_last_applied = (settings->vignette > 0) | (settings->rolloff > 0) << 1 |
        (look->mono && (settings->wc || settings->mg)) << 2 |
        (settings->shadow > 0 || settings->highlight > 0) << 3;
    tone_effects_last_f_number = look->f_number;
    if (!x70_tone_prepare(settings, look->mono, look->f_number, description->width, description->height, &tables)) {
        tone_effects_last_status = 8;
        return false;
    }
    tone_effects_last_status = 0;
    return true;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    x70_tone_rows(&tables, view->pixels, view->rect.width / 2u, view->rect.height, view->stride, view->rect.y);
}

static const FM_StillStage stages[] = {
    {.kind = FM_STILL_ROW_LOCAL, .run.rows = rows},
};
static const FM_StillPass tone_pass = {
    .active = active, .prepare = prepare, .stages = stages, .stage_count = 1,
};
FM_STILL_PASS(tone, 381, FM_LOOK_TONE, .pass = &tone_pass, .latch = latch);
