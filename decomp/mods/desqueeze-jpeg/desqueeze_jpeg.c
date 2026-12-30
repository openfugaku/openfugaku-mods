/* DESQUEEZE JPEG: the saved picture has the shape an anamorphic adapter's picture has once it is
 * corrected. Where DESQUEEZE corrects the live view the row turns the same factor on for the
 * JPEG; elsewhere the row has the factors itself. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_screen_live_stretch.h"
#include "fm_still_shape.h"
#include "shape_aspect.h"
#include "fm_json.h"

FM_FEATURE("DESQUEEZE JPEG");

#if FM_PICTURE_SAVES_STRETCHED && FM_SCREEN_STRETCHES_LIVE
static const struct FM_ActionChoiceDeclaration on_off[] = {{"ON", 1, 0, "on"}, {"OFF", 0, 0, "off"}};
FM_ACTION(shape_jpeg, .label = "DESQUEEZE JPEG", .value = &shape_desqueeze_jpeg,
          FM_CHOICES(on_off), .settings = &shape_settings, .assign = FM_ASSIGN_WORDED);
FM_MENU(shape_jpeg, VALUE(shape_jpeg));
/* After DESQUEEZE. */
FM_MENU_ATTACH(shape_jpeg, IN(shape), ORDER(5));

static void enroll(void) { shape_register(SHAPE_JPEG); }
FM_ON(FM_BootScreenOn, enroll);

static void select_stretch(const struct FM_CaptureFormatsQuery *event)
{
    if (shape_desqueeze_jpeg) event->selection->desqueeze = (uint16_t)shape_desqueeze_ratio();
}
FM_ON(FM_CaptureFormatsQuery, select_stretch);

#elif FM_PICTURE_SAVES_STRETCHED
volatile int FM_DesqueezeJpeg_choice = FM_SAVED_DESQUEEZE;
static const struct FM_ActionChoiceDeclaration factors[] = {
    {"OFF", 0, 0, "off"},
    {"1.25X", 1, 0, "1-25x"},
    {"1.33X", 2, 0, "1-33x"},
    {"1.50X", 3, 0, "1-50x"},
    {"1.60X", 4, 0, "1-60x"},
    {"1.80X", 5, 0, "1-80x"},
    {"2.00X", 6, 0, "2-00x"},
};
FM_CHOICE_SETTING(desqueeze_jpeg_setting, "desqueeze_jpeg", FM_DesqueezeJpeg_choice, factors);
FM_ACTION(desqueeze_jpeg, .label = "DESQUEEZE JPEG", .value = &FM_DesqueezeJpeg_choice,
          FM_CHOICES(factors), .settings = &desqueeze_jpeg_setting);
FM_MENU(desqueeze_jpeg, VALUE(desqueeze_jpeg));
FM_MENU_ATTACH(desqueeze_jpeg, OPTIONAL(IN(shape)), ORDER(4));

static void select_stretch(const struct FM_CaptureFormatsQuery *event)
{
    unsigned int index = __atomic_load_n(&FM_DesqueezeJpeg_choice, __ATOMIC_RELAXED);
    static const unsigned short ratios[] = {100, 125, 133, 150, 160, 180, 200};
    if (index && index < sizeof ratios / sizeof ratios[0] && !FM_FEATURE_HIDDEN())
        event->selection->desqueeze = ratios[index];
}
FM_ON(FM_CaptureFormatsQuery, select_stretch);
#endif
