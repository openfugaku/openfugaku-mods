#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_menu_declare.h"

extern volatile int FM_DateStamp_choice;
static const struct FM_ActionChoiceDeclaration choices[] = {
    {"OFF", 0, 0, "off"},
    {"ORANGE DATE", 1, 0, "orange-date"}, {"WHITE DATE", 2, 0, "white-date"},
    {"YELLOW DATE", 3, 0, "yellow-date"}, {"ORANGE TIME", 4, 0, "orange-time"},
    {"WHITE TIME", 5, 0, "white-time"}, {"YELLOW TIME", 6, 0, "yellow-time"},
};
FM_CHOICE_SETTING(stamp_setting, "date_stamp", FM_DateStamp_choice, choices);
FM_ACTION(date_stamp, .label = "DATE STAMP",
          .value = &FM_DateStamp_choice, FM_CHOICES(choices), .settings = &stamp_setting);
FM_MENU(date_stamp, VALUE(date_stamp));
FM_MENU_ATTACH(date_stamp, IN(fujimod_page), ORDER(29));
