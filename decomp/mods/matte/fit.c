/* MATTE where a still pass fits the photograph inside the border. It is the last of the looks: the matte frames the
 * finished photograph, its film border and date stamp included. RAW CONVERSION goes without. */
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_picture_canvas.h"
#include "fm_still_feature.h"
#include "inset_choices.h"

#if FM_PICTURE_CANVAS_FITS
/* 0 OFF, 1-3 WHITE THIN, MEDIUM, THICK, 4-6 BLACK THIN, MEDIUM, THICK. */
volatile int FM_Matte_choice = FM_SAVED_MATTE;

static const void *latch(const FM_StillShot *shot)
{
    static struct FM_PictureFit fit;
    const unsigned int choice = (unsigned int)FM_Matte_choice;
    if (shot->origin != FM_STILL_CAPTURE || shot->output != FM_STILL_JPEG || !FM_StillInTime(shot) ||
        !choice || choice >= MATTE_INSET_COUNT)
        return NULL;
    fit = (struct FM_PictureFit){.border = matte_inset_border(choice), .luma = matte_inset_luma(choice)};
    return &fit;
}
FM_STILL_PASS(matte, FM_FEATURE_KEY, FM_LOOK_MATTE, .pass = &FM_PictureShape_fitPass, .latch = latch);
#endif
