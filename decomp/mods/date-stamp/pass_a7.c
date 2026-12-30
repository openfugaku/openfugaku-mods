#include "pass.h"
#include "xpp_still.h"
#include "fm_look_order.h"
#include "fm_picture_effects.h"

extern void calendar_read(unsigned char *fields);

/* A combined photo's own time, in place of the camera's clock. */
static struct stamp_clock finish_clock;
static bool finishing;

void FM_DateStampReadClock(struct stamp_clock *clock)
{
    if (finishing) {
        *clock = finish_clock;
        return;
    }
    unsigned char now[6] = {0};
    calendar_read(now);
    *clock = (struct stamp_clock){now[0], now[1], now[2], now[3], now[4]};
}

bool FM_DateStampOnNegative(void)
{
    return false;
}

static const void *latch(const FM_StillShot *shot)
{
    static int settings;
    finishing = false;
    settings = shot->origin == FM_STILL_CAPTURE && !shot->small ? FM_DateStampValue(shot->origin) : 0;
    return settings ? &settings : NULL;
}

static void answer_effects(const struct FM_PictureEffectsAsked *asked)
{
    const int settings = FM_DateStampValue(FM_STILL_CAPTURE);
    if (settings > 0)
        *asked->settings |= (unsigned int)settings << FM_PICTURE_EFFECTS_STAMP;
}
FM_ON(FM_PictureEffectsAsked, answer_effects);

static const void *combined(const struct FM_PictureEffectsFinish *photo)
{
    static int settings;
    const struct FM_PictureEffectsTime *taken = photo->taken;
    settings = (int)FM_PictureEffects_field(photo->settings, FM_PICTURE_EFFECTS_STAMP, 6);
    finishing = true;
    finish_clock = (struct stamp_clock){(unsigned char)(taken->year % 100u), taken->month, taken->day, taken->hour, taken->minute};
    return settings ? &settings : NULL;
}

/* The stamp is drawn on the frames of a burst too. */
FM_STILL_PASS(stamp, 50, FM_LOOK_STAMP, .pass = &FM_DateStampPass, .latch = latch, .combined = combined);
