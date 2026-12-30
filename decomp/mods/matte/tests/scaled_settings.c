/* settings.c as the X-T4 builds it (FM_PICTURE_CANVAS_SCALES), beside another camera's in one program: its names begin with
 * Scaled_ here. */
#define Matte_enabled Scaled_enabled
#define Matte_colorSetting Scaled_colorSetting
#define Matte_borderSetting Scaled_borderSetting
#define Matte_shrinkSetting Scaled_shrinkSetting
#define Matte_ratioWidth Scaled_ratioWidth
#define Matte_ratioHeight Scaled_ratioHeight
#define Matte_settings Scaled_settings
#include "../../lib/picture-shape/xp4/scaled-canvas/include/target/fm_picture_canvas_facts.h"
#include "../settings.c"
_Static_assert(FM_PICTURE_CANVAS_SCALES && !FM_PICTURE_CANVAS_GROWS, "the X-T4's settings");

volatile int Scaled_enabled, Scaled_colorSetting, Scaled_borderSetting = MATTE_BORDER_5_PERCENT, Scaled_shrinkSetting = 1,
    Matte_ratioKind = MATTE_RATIO_AS_PHOTO;
volatile unsigned short Scaled_ratioWidth, Scaled_ratioHeight;
