/* Stock call sites of the shared menu logic in x70_menu_body.h, for the
 * bodies whose firmware locates them (lib/menu target_libs). */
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

/* overlay_poll_tick (every 125 ms) redraws when its timer expiry reports a
 * change. */
extern int overlay_expire_timers(void);
extern int overlay_poll_tick(void);
int x70_menu_overlay_tick_changes(void)
{
    int changed = overlay_expire_timers();
    if (x70_menu_overlay_tick_forces())
        changed = 1;
    return changed;
}
FM_HOOK_CALL(overlay_poll_tick, overlay_expire_timers, 1, x70_menu_overlay_tick_changes);
