#include "fm_picture_effects.h"

FM_EVENT_DEFINE(FM_PictureSeriesAsked);
FM_EVENT_DEFINE(FM_PictureEffectsAsked);
FM_EVENT_DEFINE(FM_PictureEffectsFinish);

int FM_PictureEffects_inSeries(void)
{
    int series = 0;
    const struct FM_PictureSeriesAsked asked = {&series};
    FM_PictureSeriesAsked_emit(&asked);
    return series;
}

unsigned int FM_PictureEffects_value(void)
{
    unsigned int settings = 0;
    const struct FM_PictureEffectsAsked asked = {&settings};
    FM_PictureEffectsAsked_emit(&asked);
    return FM_PictureEffects_inSeries() ? settings | FM_PICTURE_EFFECTS_SERIES : settings;
}

int FM_PictureEffects_finish(unsigned char *pixels, unsigned int width, unsigned int height, unsigned int pitch,
                             unsigned int settings, const struct FM_PictureEffectsTime *taken)
{
    int failed = 0;
    const struct FM_PictureEffectsFinish finish = {pixels, width, height, pitch, settings, taken, &failed};
    if (settings & FM_PICTURE_EFFECTS_SERIES && settings & FM_PICTURE_EFFECTS_DRAWN)
        FM_PictureEffectsFinish_emit(&finish);
    return !failed;
}
