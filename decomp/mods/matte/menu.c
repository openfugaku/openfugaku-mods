#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include "fm_features.h"
#include "fm_still_effect_availability.h"
#include "fm_menu_declare.h"
#include "fm_picture_aspect.h"
#include "shape_aspect.h"
#include "x70_settings.h"
#include "matte_mod.h"

#if FM_PICTURE_CANVAS_GROWS
#include "matte_menu.h"

static const struct FM_ActionChoiceDeclaration modes[] = {{"OFF", 0}, {"ON", 1}};
static const struct FM_ActionChoiceDeclaration borders[] = {
    {"8 PX", MATTE_BORDER_8_PX}, {"64 PX", MATTE_BORDER_64_PX}, {"128 PX", MATTE_BORDER_128_PX},
    {"5%", MATTE_BORDER_5_PERCENT}, {"10%", MATTE_BORDER_10_PERCENT}, {"25%", MATTE_BORDER_25_PERCENT}
};
static const int borderValues[6] = {MATTE_BORDER_8_PX, MATTE_BORDER_64_PX, MATTE_BORDER_128_PX,
                                     MATTE_BORDER_5_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_25_PERCENT};
static const char *const borderNames[6] = {"8_px", "64_px", "128_px",
                                           "5_percent", "10_percent", "25_percent"};

static char ratio_labels[SHAPE_ASPECT_RATIO_CAPACITY][SHAPE_ASPECT_RATIO_LABEL_SIZE];
/* The build reads .option_limit as a number: OFF and every catalog slot. */
#define MATTE_RATIO_OPTION_LIMIT 20
_Static_assert(MATTE_RATIO_OPTION_LIMIT == SHAPE_ASPECT_RATIO_CAPACITY + 1,
               "OFF and every ratio slot");

/* Stock's own proportions, and the added ones while a still can be cropped. */
static bool available(image_aspect_ratio_t ratio)
{
    return shape_aspect_ratio_native(ratio) || FM_PictureShape_cropsAspect();
}

static int ratioCount(uint32_t item)
{
    (void)item;
    return 1 + (int)shape_aspect_ratio_count(1);
}

static void ratioOption(uint32_t item, int index, struct FM_ActionOption *out)
{
    image_aspect_ratio_t ratio;
    (void)item;
    if (index < 0) return;
    if (index == 0) {
        out->key = 0;
        out->allowed = 1;
        out->name = "off";
        copyText(out->caption.utf8, sizeof out->caption.utf8, "OFF");
        return;
    }
    --index;
    if ((unsigned int)index >= shape_aspect_ratio_count(1)) return;
    ratio = shape_aspect_ratio_at((unsigned int)index, 1);
    shape_aspect_ratio_label_at((unsigned int)index, 1, ratio_labels[index]);
    out->key = (uint32_t)index + 1u;
    out->allowed = available(ratio);
    out->name = ratio_labels[index];
    copyText(out->caption.utf8, sizeof out->caption.utf8, ratio_labels[index]);
}

static int ratioRead(uint32_t item)
{
    int index;
    (void)item;
    if (!Matte_ratioWidth || !Matte_ratioHeight) return 0;
    index = shape_aspect_ratio_index((image_aspect_ratio_t){Matte_ratioWidth, Matte_ratioHeight}, 1);
    return index < 0 ? 0 : index + 1;
}

static enum FM_Result ratioWrite(uint32_t item, int value)
{
    image_aspect_ratio_t ratio;
    (void)item;
    if (value < 0 || value >= ratioCount(0)) return FM_Result_REJECTED;
    if (!value) {
        Matte_ratioWidth = Matte_ratioHeight = 0;
    } else {
        ratio = shape_aspect_ratio_at((unsigned int)value - 1u, 1);
        if (!available(ratio)) return FM_Result_REJECTED;
        Matte_ratioWidth = ratio.width;
        Matte_ratioHeight = ratio.height;
    }
    return FM_Result_DONE;
}

/* SHRINK TO FIT makes every border size clamp into the shot's own canvas.
 * With it off, a border whose untrimmed canvas exceeds the panorama-proven
 * encoder class is shown but cannot be chosen: the capture's own rule
 * (Matte_borderComposes), which the MakerNote also follows. */
static int borderAllowed(unsigned int border)
{
    if (Matte_shrinkSetting == 1) return 1;
    return Matte_borderComposes(border, 0);
}

static int borderCount(uint32_t item)
{
    (void)item;
    return 6;
}

static void borderOption(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    if (index < 0 || index >= 6) return;
    out->key = (uint32_t)borderValues[index];
    out->allowed = borderAllowed((unsigned int)borderValues[index]) != 0;
    out->name = borderNames[index];
    copyText(out->caption.utf8, sizeof out->caption.utf8, borders[index].caption);
}

static int borderRead(uint32_t item)
{
    (void)item;
    return Matte_borderSetting;
}

static enum FM_Result borderWrite(uint32_t item, int value)
{
    int index;
    (void)item;
    for (index = 0; index < 6 && borderValues[index] != value; ++index) {}
    if (index == 6 || !borderAllowed((unsigned int)value))
        return FM_Result_REJECTED;
    Matte_borderSetting = value;
    return FM_Result_DONE;
}

FM_STILL_EFFECT_ACTION_ENABLED(Matte_stillEffectEnabled,
                              FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_RAW_JPEG |
                              FM_StillEffectMode_CONTINUOUS | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_MENU_STATUS(Matte_stillEffectStatus,
                            FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_RAW_JPEG |
                            FM_StillEffectMode_CONTINUOUS | FM_StillEffectMode_HEIF)

FM_ACTION(matte_enabled, .label = "MATTE", .value = &Matte_enabled,
          .enabled = Matte_stillEffectEnabled,
          FM_CHOICES(modes), .settings = &Matte_settings);
FM_ACTION(matte_color, .label = "MATTE COLOR", .value = &Matte_colorSetting,
          .enabled = Matte_stillEffectEnabled,
          FM_CHOICES(colors), .settings = &Matte_settings);
FM_ACTION(matte_border, .label = "BORDER SIZE",
          .read = borderRead, .write = borderWrite,
          .enabled = Matte_stillEffectEnabled,
          .count = borderCount, .option = borderOption, .option_limit = 6,
          .option_names = borderNames, .settings = &Matte_settings);
FM_ACTION(matte_shrink, .label = "SHRINK TO FIT", .value = &Matte_shrinkSetting,
          .enabled = Matte_stillEffectEnabled,
          FM_CHOICES(modes), .settings = &Matte_settings);
FM_ACTION(matte_ratio, .label = "MATTE ASPECT RATIO", .read = ratioRead, .write = ratioWrite,
          .enabled = Matte_stillEffectEnabled,
          .count = ratioCount, .option = ratioOption, .option_limit = MATTE_RATIO_OPTION_LIMIT,
          .settings = &Matte_settings);

FM_MENU(matte, PAGE("MATTE", STATUS(Matte_stillEffectStatus)));
/* Right after IMAGE QUALITY, whose saved size it changes. */
FM_MENU_ATTACH(matte, AFTER(image_quality), ORDER(20));
FM_MENU(matte_enabled, VALUE(matte_enabled));
FM_MENU_ATTACH(matte_enabled, IN(matte), ORDER(10));
FM_MENU(matte_color, VALUE(matte_color));
FM_MENU_ATTACH(matte_color, IN(matte), ORDER(11));
FM_MENU(matte_border, VALUE(matte_border));
FM_MENU_ATTACH(matte_border, IN(matte), ORDER(12));
FM_MENU(matte_shrink, VALUE(matte_shrink));
FM_MENU_ATTACH(matte_shrink, IN(matte), ORDER(13));
FM_MENU(matte_ratio, VALUE(matte_ratio));
FM_MENU_ATTACH(matte_ratio, IN(matte), ORDER(14));

static int FM_Matte_recipeRatioCount(void)
{
    return ratioCount(0);
}

static int FM_Matte_packRatio(image_aspect_ratio_t ratio)
{
    return (int)((uint32_t)ratio.width << 16 | ratio.height);
}

static image_aspect_ratio_t FM_Matte_unpackRatio(int stored)
{
    return IMAGE_ASPECT_RATIO((uint32_t)stored >> 16, (uint16_t)stored);
}

static int FM_Matte_recipeRatio(int position)
{
    return position ? FM_Matte_packRatio(shape_aspect_ratio_at((unsigned int)position - 1u, 1)) : 0;
}

static int FM_Matte_recipeRatioPosition(int stored)
{
    if (!stored) return 0;
    int index = shape_aspect_ratio_index(FM_Matte_unpackRatio(stored), 1);
    return index < 0 ? -1 : index + 1;
}

static void FM_Matte_recipeRatioText(int stored, char *out)
{
    if (stored) image_aspect_ratio_format(FM_Matte_unpackRatio(stored), out);
    else copyText(out, FM_CUSTOM_RATIO_TEXT, "OFF");
}

static int FM_Matte_customCurrent(int *values)
{
    int border = Matte_borderSetting ? Matte_borderSetting : MATTE_BORDER_5_PERCENT;
    int index;
    for (index = 0; index < 6 && borderValues[index] != border; ++index) {}
    if (index == 6) return 0;
    values[0] = Matte_enabled;
    values[1] = Matte_colorSetting;
    values[2] = index;
    values[3] = Matte_shrinkSetting;
    values[4] = FM_Matte_packRatio(IMAGE_ASPECT_RATIO(Matte_ratioWidth, Matte_ratioHeight));
    return 1;
}

static void FM_Matte_customApply(const int *values, int persist)
{
    image_aspect_ratio_t ratio = FM_Matte_unpackRatio(values[4]);
    Matte_colorSetting = values[1];
    Matte_borderSetting = borderValues[values[2]];
    Matte_shrinkSetting = values[3];
    Matte_ratioWidth = ratio.width;
    Matte_ratioHeight = ratio.height;
    Matte_enabled = values[0];
    if (persist) FM_NativeSettingsRequestSave(&Matte_settings, 0);
    else FM_NativeSettingsPublish(&Matte_settings);
}

static const struct FM_CustomChoices FM_Matte_ratioChoices = {
    FM_Matte_recipeRatioCount, FM_Matte_recipeRatio, FM_Matte_recipeRatioPosition, FM_Matte_recipeRatioText,
};
static const char *const FM_Matte_modes[] = {"OFF", "ON"};
static const char *const FM_Matte_colors[] = {"WHITE", "BLACK", "50% GRAY"};
static const char *const FM_Matte_borders[] = {"8 PX", "64 PX", "128 PX", "5%", "10%", "25%"};
/* The records the build writes for the rows. */
extern const struct x70_menu_item matte_enabled_item, matte_color_item, matte_border_item,
    matte_shrink_item, matte_ratio_item;
static const struct FM_CustomValue FM_Matte_customValues[] = {
    {"MATTE", "MATTE", FM_Matte_modes, &matte_enabled_item, "matte_enabled"},
    {"MATTE COLOR", "MATTE COLOR", FM_Matte_colors, &matte_color_item, "matte_color"},
    {"BORDER SIZE", "BORDER SIZE", FM_Matte_borders, &matte_border_item, "matte_border"},
    {"SHRINK TO FIT", "SHRINK TO FIT", FM_Matte_modes, &matte_shrink_item, "matte_shrink"},
    {"MATTE ASPECT RATIO", "ASPECT RATIO", 0, &matte_ratio_item, "matte_ratio"},
};
FM_CUSTOM_SETTING(matte) = {
    .values = FM_Matte_customValues, .current = FM_Matte_customCurrent, .apply = FM_Matte_customApply,
    .ratio_choices = &FM_Matte_ratioChoices,
};
#endif
