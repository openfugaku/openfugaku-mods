/* Two effects and a series answer; the combined photo is drawn on only for a series with effects. */
#include "fm_picture_effects.h"
#include <assert.h>

static int series, stamp, leaks, drawn;

static void answer_series(const struct FM_PictureSeriesAsked *asked) { *asked->series |= series; }
FM_ON(FM_PictureSeriesAsked, answer_series);
static void answer_stamp(const struct FM_PictureEffectsAsked *asked) { *asked->settings |= (unsigned int)stamp << FM_PICTURE_EFFECTS_STAMP; }
FM_ON(FM_PictureEffectsAsked, answer_stamp);
static void answer_leaks(const struct FM_PictureEffectsAsked *asked) { *asked->settings |= (unsigned int)leaks << FM_PICTURE_EFFECTS_LEAKS; }
FM_ON(FM_PictureEffectsAsked, answer_leaks);
static void draw(const struct FM_PictureEffectsFinish *photo)
{
    ++drawn;
    assert(photo->width == 8 && photo->taken->year == 2026 && FM_PictureEffects_field(photo->settings, FM_PICTURE_EFFECTS_LEAKS, 5) == 9);
    *photo->failed = photo->pixels[0] == 1;
}
FM_ON(FM_PictureEffectsFinish, draw);

int main(void)
{
    static const struct FM_PictureEffectsTime taken = {2026, 12, 2, 17, 18};
    unsigned char pixels[1] = {0};
    unsigned int value;
    assert(FM_PictureEffects_value() == 0 && !FM_PictureEffects_inSeries());
    stamp = 5, leaks = 9;
    value = FM_PictureEffects_value();
    assert(value == (5u | 9u << 6) && !(value & FM_PICTURE_EFFECTS_SERIES));
    assert(FM_PictureEffects_finish(pixels, 8, 8, 16, value, &taken) && drawn == 0); /* drawn in already */
    series = 1;
    value = FM_PictureEffects_value();
    assert(value == (5u | 9u << 6 | FM_PICTURE_EFFECTS_SERIES) && FM_PictureEffects_inSeries());
    assert(FM_PictureEffects_finish(pixels, 8, 8, 16, value, &taken) && drawn == 1);
    pixels[0] = 1;
    assert(!FM_PictureEffects_finish(pixels, 8, 8, 16, value, &taken) && drawn == 2);
    stamp = leaks = 0;
    assert(FM_PictureEffects_value() == FM_PICTURE_EFFECTS_SERIES);
    assert(FM_PictureEffects_finish(pixels, 8, 8, 16, FM_PICTURE_EFFECTS_SERIES, &taken) && drawn == 2);
    return 0;
}
