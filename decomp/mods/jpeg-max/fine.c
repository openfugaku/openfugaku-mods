/* ULTRAFINE JPEG as a switch over FINE, on encoders that ask for each still. */
#include "fm_features.h"
#include "fm_ultrafine.h"
#if FM_ULTRAFINE_SWITCH
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_json.h"
#include "fm_menu_declare.h"
#include "fm_still_jpeg.h"

volatile int FM_JpegMax_ultrafine = FM_JPEG_ULTRAFINE;

static void fine(const struct FM_StillJpegFine *request)
{
    if (!FM_FEATURE_HIDDEN())
        *request->ultrafine = __atomic_load_n(&FM_JpegMax_ultrafine, __ATOMIC_RELAXED);
}
FM_ON(FM_StillJpegFine, fine);

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"OFF", 0, 0, "off"},
    {"ON", 1, 0, "on"},
};
FM_CHOICE_SETTING(setting, "ultrafine_jpeg", FM_JpegMax_ultrafine, choices);
FM_ACTION(ultrafine_jpeg, .label = "ULTRAFINE JPEG",
          .value = &FM_JpegMax_ultrafine, FM_CHOICES(choices), .settings = &setting);
FM_MENU(ultrafine_jpeg, VALUE(ultrafine_jpeg));
FM_MENU_ATTACH(ultrafine_jpeg, OPTIONAL(IN(fujimod_page)), ORDER(20));
#endif
