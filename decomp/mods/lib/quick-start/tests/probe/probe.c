/* QUICK START is exercised through the stock entry it overrides and its
 * exported cardio hook; the probe sets the saved window, as the settings
 * decoder does (harness writes may not change the linked payload). */
#include "x70mod.h"
#include "x70_menu_setup.h"

#define PROBE_EXPORT __attribute__((used, section(".text.x70mod_runtime")))

PROBE_EXPORT int probe_quick_start(int seconds)
{
    x70_quick_start_seconds = seconds;
    return 0;
}
