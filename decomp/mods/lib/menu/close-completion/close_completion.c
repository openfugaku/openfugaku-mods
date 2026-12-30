/* Stock call sites of lib/menu's close completion in x70_menu_body.h, for the
 * bodies whose firmware locates them (lib/menu target_libs; X30 1.03 through
 * tools/bringup/locators/option_action.py). */
#include "x70mod.h"
#include "../include/x70_menu_body.h"

/* Stock's option action (execution 0x23), from the requests that complete a
 * menu close. */
extern int ui_handle_option_action(int action, int option, int value);
extern int finder_validate_avout_request(void);
extern int finder_close_route_avout(void);
extern int ui_state_00b2_event_0_state_0_01009be0(void);
int x70_menu_option_action(int action, int option, int value)
{
    return ui_handle_option_action(action, x70_menu_close_option(action, option), value);
}
FM_HOOK_CALL(finder_validate_avout_request, ui_handle_option_action, 1, x70_menu_option_action);
FM_HOOK_CALL(finder_close_route_avout, ui_handle_option_action, 1, x70_menu_option_action);
FM_HOOK_CALL(ui_state_00b2_event_0_state_0_01009be0, ui_handle_option_action, 1, x70_menu_option_action);
