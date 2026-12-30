/* MATTE where a still is scaled down inside its own memory: what border the next photo gets. The drawing is the last of
 * the looks: the border frames the finished photograph, its film border and date stamp included. A frame of continuous
 * drive gets it too: its header already has the size of the border's window. */
#include "matte_mod.h"

#if FM_PICTURE_CANVAS_SCALES
#include "fm_event.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_playback_large_photo.h"
#include "fm_still_feature.h"

volatile int Matte_enabled;
volatile int Matte_colorSetting;
volatile int Matte_borderSetting = MATTE_BORDER_5_PERCENT;
volatile int Matte_shrinkSetting = 1;
volatile unsigned short Matte_ratioWidth, Matte_ratioHeight;
volatile int Matte_ratioKind = MATTE_RATIO_AS_PHOTO;

static bool border(struct FM_PictureBorder *out)
{
    static const unsigned char lumas[] = {[MATTE_COLOR_WHITE] = 255, [MATTE_COLOR_BLACK] = 0, [MATTE_COLOR_GRAY_50] = 128};
    static const unsigned char ratios[] = {
        [MATTE_RATIO_EQUAL] = FM_PICTURE_BORDER_EQUAL,
        [MATTE_RATIO_AS_PHOTO] = FM_PICTURE_BORDER_AS_PHOTO,
        [MATTE_RATIO_FIXED] = FM_PICTURE_BORDER_FIXED,
    };
    const int color = Matte_colorSetting, percent = Matte_borderSetting - MATTE_BORDER_PERCENT, ratio = Matte_ratioKind;
    if (Matte_enabled != 1 || FM_FEATURE_HIDDEN() || percent < 1 || percent > MATTE_BORDER_PERCENTS || color < 0 ||
        color > MATTE_COLOR_GRAY_50 || ratio < 0 || ratio > MATTE_RATIO_FIXED)
        return false;
    *out = (struct FM_PictureBorder){
        .percent = (unsigned int)percent, .ratio = (enum FM_PictureBorderRatio)ratios[ratio],
        .width = Matte_ratioWidth, .height = Matte_ratioHeight, .luma = lumas[color],
        .around = !Matte_shrinkSetting,
    };
    return true;
}
static void enroll(void)
{
    FM_PictureShape_setBorder(border);
    /* At every start, whatever is set or hidden: large photos that were saved earlier must still show whole. */
    FM_PlaybackLargePhoto_show(FM_PICTURE_CANVAS_AROUND_WIDTH, FM_PICTURE_CANVAS_AROUND_HEIGHT);
}
FM_ON(FM_BootSettings, enroll);

FM_STILL_PASS(matte, FM_FEATURE_KEY, FM_LOOK_MATTE, .pass = &FM_PictureShape_scaledPass, .latch = FM_PictureShape_scaledShot);
#endif
