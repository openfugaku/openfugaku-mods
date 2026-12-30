/* Stock decides in one routine whether the event its UI task dispatches is
 * activity (ui_machine_0_action_75_helper_5, X70 1.10 0x0103d290): unless the
 * event is one of its own timer or status events, it restarts auto power-off
 * (timer 3) and, on the shooting display, the inactivity timer that dims the
 * screen (timer 31; stock's name ui_cancel_timer31 restarts it).
 *
 * An x70_menu_post reaches that routine as an empty event: the packet reader
 * consumed it, and stock dispatches one anyway. Stock's own menu restarts
 * neither timer for it, but over the shooting display every frame the menu
 * draws would keep the camera awake. Here the menu's own work is not
 * activity, wherever it runs; a key the menu takes still is, and so is a post
 * that delivers a touch the menu kept from stock (x70_menu_post_is_input). */
#include "x70mod.h"
#include "../include/x70_menu_body.h"

extern void ui_machine_0_action_75_helper_5(void);
extern void ui_restart_timer3_from_settings(void);
extern void ui_cancel_timer31(void);

void FM_MenuActivity_restartPowerOff(void)
{
    if (!x70_menu_dispatch_is_post()) ui_restart_timer3_from_settings();
}

void FM_MenuActivity_restartDimming(void)
{
    if (!x70_menu_dispatch_is_post()) ui_cancel_timer31();
}

FM_HOOK_CALL(ui_machine_0_action_75_helper_5, ui_restart_timer3_from_settings, 1,
              FM_MenuActivity_restartPowerOff);
FM_HOOK_CALL(ui_machine_0_action_75_helper_5, ui_cancel_timer31, 1,
              FM_MenuActivity_restartDimming);
