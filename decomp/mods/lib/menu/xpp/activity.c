/* Stock decides in one routine (ui_activity_gate, X-T20 2.11 0x0148b608)
 * whether the event its UI task dispatches is activity. If it is, the routine
 * restarts AUTO POWER OFF (timer 3) and, on the shooting display, the timer
 * that dims the screen.
 *
 * An x70_menu_post leaves an empty event, and stock dispatches it. Stock's key
 * test here is "code < 0x6000" (0x014d5f44), which the empty event's code 0
 * passes: every frame the menu draws would keep the camera awake. The
 * X-Processor 4 bodies test from code 1, so they need none of this.
 *
 * The menu's own work is not activity. A key the menu takes still is, and so
 * is a post that delivers a touch (x70_menu_post_is_input). */
#include "fm_hook.h"
#include "x70_menu.h"

/* Nonzero returns to the caller without running stock's decision: no activity. */
int FM_MenuActivity_gate(unsigned int *args)
{
    (void)args;
    return x70_menu_dispatch_is_post();
}

FM_HOOK_ENTRY_ARGS(ui_activity_gate, FM_MenuActivity_gate);
