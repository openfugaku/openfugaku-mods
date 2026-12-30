/* DIGITAL CROP's row in SHAPE & ASPECT, for every body without a stock
 * digital teleconverter. Each choice names the 35 mm-equivalent focal length
 * it gives with the lens attached now, "49mm (1.40x)", or only the factor
 * when the body has no focal length (lib/crop-focal-length). The captions are
 * computed whenever a menu draws them, so they follow zoom and lens changes. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_capture_formats.h"
#include "fm_crop_focal_length.h"
#include "fm_json.h"
#include "fm_lens.h"
#include "fm_menu_declare.h"

extern volatile int FM_DigitalCrop_choice;
static const struct FM_ActionChoiceDeclaration digital_crop_options[] = {
    FM_CAPTURE_ZOOMS(FM_CAPTURE_ZOOM_CHOICE)
};
static const unsigned short digital_crop_factors[] = {FM_CAPTURE_ZOOMS(FM_CAPTURE_ZOOM_FACTOR)};
#define DIGITAL_CROP_OPTIONS 5
_Static_assert(sizeof digital_crop_options / sizeof digital_crop_options[0] == DIGITAL_CROP_OPTIONS,
               "One caption per crop factor");
FM_CHOICE_SETTING(digital_crop_setting, "digital_crop", FM_DigitalCrop_choice, digital_crop_options);

static void caption(int index, struct FM_Text *out)
{
    FM_CropFocalLength_label(out->utf8, sizeof out->utf8, FM_Lens_equivalentFocalLength(),
                             digital_crop_factors[index]);
    out->resource = 0;
}

static int digital_crop_count(uint32_t item)
{
    (void)item;
    return DIGITAL_CROP_OPTIONS;
}

static void digital_crop_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    if (index < 0 || index >= DIGITAL_CROP_OPTIONS) return;
    caption(index, &out->caption);
    out->key = (uint32_t)index;
    out->allowed = true;
    out->name = digital_crop_options[index].name;
}

void digital_crop_value_text(struct FM_Text *out)
{
    int index = FM_DigitalCrop_choice;
    caption(index >= 0 && index < DIGITAL_CROP_OPTIONS ? index : 0, out);
}

FM_ACTION(digital_crop, .label = "DIGITAL CROP", .value = &FM_DigitalCrop_choice,
          .count = digital_crop_count, .option = digital_crop_option,
          .option_limit = DIGITAL_CROP_OPTIONS, .settings = &digital_crop_setting);
FM_MENU(digital_crop, VALUE(digital_crop, TEXT(digital_crop_value_text)));
FM_MENU_ATTACH(digital_crop, IN(shape), ORDER(8));
