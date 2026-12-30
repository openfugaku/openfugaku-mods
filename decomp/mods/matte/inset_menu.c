#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_menu_declare.h"
#include "fm_picture_canvas.h"
#include "fm_json.h"
#include "inset_choices.h"

#if FM_PICTURE_CANVAS_INSETS || FM_PICTURE_CANVAS_FITS
extern volatile int FM_Matte_choice;
#define CHOICE(value, label, name) {label, value, 0, name},
static const struct FM_ActionChoiceDeclaration choices[] = {MATTE_INSET_CHOICES(CHOICE)};
/* The X-S10's first MATTE saved the names. */
FM_NAMED_CHOICE_SETTING(matte_setting, "matte", FM_Matte_choice, choices, "value");
FM_ACTION(matte, .label = "MATTE", .value = &FM_Matte_choice,
          FM_CHOICES(choices), .settings = &matte_setting, .assign = FM_ASSIGN_WORDED);
FM_MENU(matte, VALUE(matte));
#if FM_PICTURE_CANVAS_INSETS
FM_MENU_ATTACH(matte, OPTIONAL(IN(shape)), ORDER(5));
#else
FM_MENU_ATTACH(matte, IN(shooting), ORDER(360));
#endif
#endif
