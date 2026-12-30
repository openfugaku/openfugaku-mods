#include "capture.h"
#include "fm_tone_presets.h"

#ifndef FM_VIGNETTE
#define FM_VIGNETTE 0
#endif
#ifndef FM_ROLLOFF
#define FM_ROLLOFF 0
#endif
#ifndef FM_SPLIT_TONE
#define FM_SPLIT_TONE 0
#endif

volatile int FM_Tone_vignette = FM_VIGNETTE;
volatile int FM_Tone_rolloff = FM_ROLLOFF;
volatile int FM_Tone_split = FM_SPLIT_TONE;

typedef struct {
    FM_ToneLook look;
    FM_StillRect saved;
} ToneShot;

static FM_ToneLook selected(void)
{
    return (FM_ToneLook){
        __atomic_load_n(&FM_Tone_vignette, __ATOMIC_RELAXED),
        __atomic_load_n(&FM_Tone_rolloff, __ATOMIC_RELAXED),
        __atomic_load_n(&FM_Tone_split, __ATOMIC_RELAXED),
    };
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->output == FM_STILL_JPEG && shot->origin == FM_STILL_CAPTURE &&
           shot->drive == FM_STILL_SINGLE && FM_Tone_active(selected());
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)shot;
    (void)scratch_bytes;
    ToneShot *run = state;
    run->look = selected();
    run->saved = desc->saved;
    return FM_Tone_active(run->look) && !((run->saved.x | run->saved.width) & 1u);
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    const ToneShot *run = state;
    if (((uintptr_t)view->pixels | view->stride) & 3u)
        return FM_STILL_SKIP;
    /* No aperture in this event. Use the library's wide-open curve. */
    return FM_Tone_prepare(run->look, 0, run->saved.width, run->saved.height, scratch.slots[0])
        ? FM_STILL_APPLY : FM_STILL_SKIP;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    const ToneShot *run = state;
    const FM_StillRect saved = run->saved;
    unsigned int first = view->rect.y > saved.y ? view->rect.y : saved.y;
    unsigned int end = view->rect.y + view->rect.height;
    if (end > saved.y + saved.height)
        end = saved.y + saved.height;
    if (first < end) {
        unsigned char *pixels = view->pixels + (first - view->rect.y) * view->stride + 2u * saved.x;
        x70_tone_rows(scratch.slots[0], pixels, saved.width / 2, end - first, view->stride, first - saved.y);
    }
}

static const FM_StillScratchSpec tables = {
    sizeof(struct x70_tone_tables), _Alignof(struct x70_tone_tables),
    {FM_STILL_SETTLE, 0}, {FM_STILL_CHANGE, 0}, false,
};
static const FM_StillStage change = {.kind = FM_STILL_ROW_LOCAL, .run.rows = rows};
const FM_StillPass FM_Tone_pass = {
    .state_bytes = sizeof(ToneShot), .state_alignment = _Alignof(ToneShot),
    .scratch = &tables, .scratch_count = 1, .stages = &change, .stage_count = 1,
    .active = active, .prepare = prepare, .settle = settle,
};
