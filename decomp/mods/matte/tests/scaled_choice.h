/* What the X-T4's four rows are set to, over scaled_settings.c. */
#pragma once
#include "../stored.h"
#include "x70_settings.h"

/* percent 0 is OFF. A ratio's two numbers are PHOTO for the photo's own proportions and EQUAL for the equal border. */
enum { PHOTO = -1, EQUAL = 0 };
struct scaled_choice { int percent, color, width, height, off; };          /* off: SHRINK TO FIT OFF */

extern volatile int Scaled_enabled, Scaled_colorSetting, Scaled_borderSetting, Scaled_shrinkSetting, Matte_ratioKind;
extern volatile unsigned short Scaled_ratioWidth, Scaled_ratioHeight;
extern struct x70_settings_file Scaled_settings;

static inline void choose(struct scaled_choice choice)
{
    const int fixed = choice.width != PHOTO && choice.width != EQUAL;
    Scaled_enabled = choice.percent != 0;
    Scaled_colorSetting = choice.color;
    Scaled_shrinkSetting = !choice.off;
    if (choice.percent) Scaled_borderSetting = MATTE_BORDER_PERCENT + choice.percent;
    Matte_ratioKind = fixed ? MATTE_RATIO_FIXED : choice.width == PHOTO ? MATTE_RATIO_AS_PHOTO : MATTE_RATIO_EQUAL;
    Scaled_ratioWidth = (unsigned short)(fixed ? choice.width : 0);
    Scaled_ratioHeight = (unsigned short)(fixed ? choice.height : 0);
}

static inline int chosen(int percent, int color, int width, int height)
{
    const int kind = width == PHOTO ? MATTE_RATIO_AS_PHOTO : width == EQUAL ? MATTE_RATIO_EQUAL : MATTE_RATIO_FIXED;
    return Scaled_enabled == (percent != 0) && (!percent || Scaled_borderSetting == MATTE_BORDER_PERCENT + percent) &&
           Scaled_colorSetting == color && Matte_ratioKind == kind &&
           Scaled_ratioWidth == (kind == MATTE_RATIO_FIXED ? width : 0) &&
           Scaled_ratioHeight == (kind == MATTE_RATIO_FIXED ? height : 0);
}
