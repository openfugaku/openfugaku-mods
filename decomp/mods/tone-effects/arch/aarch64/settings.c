#include "capture.h"
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_menu_declare.h"

static const struct FM_ActionChoiceDeclaration vignette[] = {
    {"OFF", 0, 0, "off"}, {"WEAK", 1, 0, "weak"},
    {"MEDIUM", 2, 0, "medium"}, {"STRONG", 3, 0, "strong"},
};
static const struct FM_ActionChoiceDeclaration rolloff[] = {
    {"OFF", 0, 0, "off"}, {"WEAK", 1, 0, "weak"}, {"STRONG", 2, 0, "strong"},
};
static const struct FM_ActionChoiceDeclaration split[] = {
    {"OFF", 0, 0, "off"},
    {"TEAL/ORANGE WEAK", 1, 0, "teal-orange-weak"},
    {"TEAL/ORANGE STRONG", 2, 0, "teal-orange-strong"},
    {"BLUE/YELLOW WEAK", 3, 0, "blue-yellow-weak"},
    {"BLUE/YELLOW STRONG", 4, 0, "blue-yellow-strong"},
    {"GREEN/MAGENTA", 5, 0, "green-magenta"},
    {"PURPLE/ORANGE", 6, 0, "purple-orange"},
    {"PARTY FLASH WEAK", 7, 0, "party-flash-weak"},
    {"PARTY FLASH STRONG", 8, 0, "party-flash-strong"},
};

static const struct FM_ActionChoiceDeclaration lut[] = {
    {"OFF", 0, 0, "off"}, {"LUT 1", 1, 0, "lut-1"}, {"LUT 2", 2, 0, "lut-2"},
    {"LUT 3", 3, 0, "lut-3"}, {"LUT 4", 4, 0, "lut-4"}, {"LUT 5", 5, 0, "lut-5"},
    {"LUT 6", 6, 0, "lut-6"}, {"LUT 7", 7, 0, "lut-7"},
};

FM_CHOICE_SETTING(lut_setting, "lut", FM_Tone_lut, lut);
FM_CHOICE_SETTING(vignette_setting, "vignette", FM_Tone_vignette, vignette);
FM_CHOICE_SETTING(rolloff_setting, "highlight_rolloff", FM_Tone_rolloff, rolloff);
FM_CHOICE_SETTING(split_setting, "split_toning", FM_Tone_split, split);

FM_ACTION(tone_vignette, .label = "VIGNETTE",
          .value = &FM_Tone_vignette, FM_CHOICES(vignette), .settings = &vignette_setting);
FM_ACTION(tone_rolloff, .label = "HIGHLIGHT ROLLOFF",
          .value = &FM_Tone_rolloff, FM_CHOICES(rolloff), .settings = &rolloff_setting);
FM_ACTION(tone_split, .label = "SPLIT TONING",
          .value = &FM_Tone_split, FM_CHOICES(split), .settings = &split_setting);
FM_ACTION(tone_lut, .label = "LUT",
          .value = &FM_Tone_lut, FM_CHOICES(lut), .settings = &lut_setting);
FM_MENU(tone, PAGE("TONE", VALUE(tone_vignette), VALUE(tone_rolloff), VALUE(tone_split), VALUE(tone_lut)));
FM_MENU_ATTACH(tone, IN(fujimod_page), ORDER(12));
