#include "mode_switch.h"

#ifdef XPP_FOCAL_DIRECT_MODE_SWITCH

extern volatile unsigned char ui_mode, ui_mode_pending, menu_open;
extern volatile unsigned char ui_menu_entry_flags[4];
extern int ui_select_next_operation_state(unsigned int operation);
extern void ui_menu_set_destination(unsigned int menu);
extern int ui_category_code_bit_is_set(unsigned int category);
extern int ui_record_parameter_has_pending_change(unsigned int parameter);

enum { OPERATION_SETUP = 3, OPERATION_RETURN = 4 };

static int recording_busy(void)
{
    static const unsigned int shots[] = XPP_MODE_SWITCH_SHOT_CATEGORIES;
    if (ui_record_parameter_has_pending_change(XPP_MODE_SWITCH_RECORD_PARAMETER)) return 1;
    for (unsigned int i = 0; i < sizeof shots / sizeof *shots; ++i)
        if (ui_category_code_bit_is_set(shots[i])) return 1;
    return 0;
}

enum FM_XppFocal_ModeSwitch FM_XppFocal_modeSwitch(unsigned int mode)
{
    const int to_setup = mode == XPP_UI_MODE_SETUP_REC;
    if (!menu_open || ui_mode_pending ||
        ui_mode != (to_setup ? XPP_UI_MODE_REC : XPP_UI_MODE_SETUP_REC) ||
        (to_setup && recording_busy()) ||
        !ui_select_next_operation_state(to_setup ? OPERATION_SETUP : OPERATION_RETURN))
        return FM_XPP_MODE_SWITCH_WAIT;
    ui_menu_set_destination(to_setup ? XPP_MODE_SWITCH_SETUP_MENU : XPP_MODE_SWITCH_SHOOTING_MENU);
    ui_menu_entry_flags[0] = 0;
    ui_menu_entry_flags[1] = 0;
    ui_menu_entry_flags[2] = 0;
    ui_menu_entry_flags[3] = 1;
    return FM_XPP_MODE_SWITCH_STARTED;
}

#endif
