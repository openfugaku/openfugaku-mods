/* Links lib/menu-driver for its tests, which call its compiled entry points
 * with stock's side (the body's readiness, key queue, cursor and routes, the
 * UI task's posts) stubbed. */
#include "x70mod.h"
#include "x70_menu_driver.h"

volatile unsigned int fixture_wakes;

static void fixture_wake(void) { ++fixture_wakes; }

void fixture_install(void) { x70_menu_driver_set_wake(fixture_wake); }

X70_TOOL_ENTRY(fixture_install);
X70_TOOL_ENTRY(fixture_wakes);
X70_TOOL_ENTRY(x70_menu_driver_send_key);
X70_TOOL_ENTRY(x70_menu_driver_press);
X70_TOOL_ENTRY(x70_menu_driver_pressed);
X70_TOOL_ENTRY(x70_menu_driver_busy);
X70_TOOL_ENTRY(x70_menu_driver_failed);
X70_TOOL_ENTRY(x70_menu_driver_reset);
X70_TOOL_ENTRY(x70_menu_driver_switch_root);
X70_TOOL_ENTRY(x70_menu_driver_switch_step);
X70_TOOL_ENTRY(x70_menu_driver_switching_root);
X70_TOOL_ENTRY(x70_menu_driver_key_code);
