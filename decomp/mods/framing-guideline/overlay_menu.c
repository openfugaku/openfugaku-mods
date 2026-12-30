/* FRAMING GUIDELINE where the feature paints the guide itself (overlay.c). */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_menu_declare.h"
#include "fm_screen_rows.h"
#include "fm_json.h"

#if FM_SCREEN_PAINTS_ROWS
extern volatile int FM_FramingGuide_choice;
static const struct FM_ActionChoiceDeclaration framing_guide_options[] = {
    {"OFF", 0, 0, "off"},
    {"GOLDEN RATIO", 1, 0, "golden-ratio"},
    {"GOLDEN SPIRAL BOTTOM LEFT", 2, 0, "golden-spiral-bottom-left"},
    {"GOLDEN SPIRAL BOTTOM RIGHT", 3, 0, "golden-spiral-bottom-right"},
    {"GOLDEN SPIRAL TOP LEFT", 4, 0, "golden-spiral-top-left"},
    {"GOLDEN SPIRAL TOP RIGHT", 5, 0, "golden-spiral-top-right"},
    {"DYNAMIC SYMMETRY", 6, 0, "dynamic-symmetry"},
};
FM_CHOICE_SETTING(framing_guide_setting, "framing_guide", FM_FramingGuide_choice, framing_guide_options);
FM_ACTION(framing_guide, .label = "FRAMING GUIDELINE",
          .value = &FM_FramingGuide_choice, FM_CHOICES(framing_guide_options), .settings = &framing_guide_setting);
FM_MENU(framing_guide, VALUE(framing_guide));
FM_MENU_ATTACH(framing_guide, OPTIONAL(IN(fujimod_page)), ORDER(22));
#endif
