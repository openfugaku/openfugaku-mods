#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_menu_declare.h"

extern volatile int FM_Grain_choice;
static const struct FM_ActionChoiceDeclaration choices[] = {
    {"OFF", 0, 0, "off"},
    {"WEAK SMALL", 1, 0, "weak-small"}, {"WEAK LARGE", 2, 0, "weak-large"},
    {"STRONG SMALL", 3, 0, "strong-small"}, {"STRONG LARGE", 4, 0, "strong-large"},
};
FM_CHOICE_SETTING(grain_setting, "film_grain", FM_Grain_choice, choices);
FM_ACTION(film_grain, .label = "GRAIN",
          .value = &FM_Grain_choice, FM_CHOICES(choices), .settings = &grain_setting);
FM_MENU(film_grain, VALUE(film_grain));
FM_MENU_ATTACH(film_grain, IN(fujimod_page), ORDER(27));
