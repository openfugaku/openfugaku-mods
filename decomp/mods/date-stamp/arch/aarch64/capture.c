#include "api.h"
#include "clock.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_still_feature.h"
#include "fm_still_xp5_workspace.h"

FM_FEATURE("DATE STAMP");
volatile int FM_DateStamp_choice;

extern int film_borders_insets(unsigned int insets[3]) __attribute__((weak));

/* Published once on the UI task. The camera RTC can block on the power MCU,
 * so a still pass must never call it. A new boot takes a new reference. */
static FM_StampReference reference;
static bool ready;

static void read_clock(void)
{
    uint64_t frequency = FM_StillXP5Frequency();
    if (!frequency || frequency > UINT32_MAX || fuji_native_rtc_read(reference.civil, NULL))
        return;
    reference.ticks = FM_StillXP5Ticks();
    reference.hz = frequency;
    struct stamp_clock clock;
    if (FM_StampAt(&reference, reference.ticks, &clock))
        __atomic_store_n(&ready, true, __ATOMIC_RELEASE);
}

FM_ON(FM_BootBackground, read_clock);

typedef struct {
    FM_StillRect saved;
    unsigned int style;
    char text[STAMP_TEXT_MAX + 1];
} StampShot;

static unsigned int choice(void)
{
    unsigned int value = (unsigned int)__atomic_load_n(&FM_DateStamp_choice, __ATOMIC_RELAXED);
    return value <= 2 * STAMP_STYLES ? value : 0;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->output == FM_STILL_JPEG && shot->origin == FM_STILL_CAPTURE &&
           shot->drive == FM_STILL_SINGLE && choice() && __atomic_load_n(&ready, __ATOMIC_ACQUIRE);
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *desc,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)shot;
    (void)scratch_bytes;
    StampShot *run = state;
    struct stamp_clock clock;
    unsigned int value = choice();
    if (!value || (desc->saved.x & 1u) || !FM_StampAt(&reference, FM_StillXP5Ticks(), &clock))
        return false;
    run->saved = desc->saved;
    run->style = (value - 1) % STAMP_STYLES;
    return stamp_text(run->text, value > STAMP_STYLES ? STAMP_TIME : STAMP_YMD, &clock) != 0;
}

static void draw(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const StampShot *run = state;
    FM_StillRect saved = run->saved;
    struct stamp_target target = {
        .base = view->pixels + saved.y * view->stride + saved.x * 2u,
        .pitch = view->stride, .width = saved.width, .height = saved.height,
    };
    /* 1: a frame around the picture; one that prints over it takes no room. */
    unsigned int insets[3];
    if (film_borders_insets && film_borders_insets(insets) == 1) {
        target.inset_right = insets[1];
        target.inset_bottom = insets[2];
    }
    struct stamp_box box;
    stamp_draw(&target, run->text, run->style, STAMP_RIGHT, &box);
}

static const FM_StillStage change = {.kind = FM_STILL_ORDERED, .run.rows = draw};
static const FM_StillPass pass = {
    .state_bytes = sizeof(StampShot), .state_alignment = _Alignof(StampShot),
    .stages = &change, .stage_count = 1,
    .active = active, .prepare = prepare,
};

FM_STILL_PASS(still, FM_FEATURE_KEY, FM_LOOK_STAMP, .pass = &pass);
