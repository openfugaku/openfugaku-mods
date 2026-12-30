#include "fm_event.h"
#include "x70mod.h"
#include "x70_battery_meter.h"
/* Keep the public routine-test entry points in the linked payload. */
X70_SHARED void *battery_meter_probe_entries[] = {
    x70_battery_meter_start, x70_battery_meter_update, x70_battery_meter_read
};
static void battery_meter_probe_init(void) { __asm__ volatile("" : : "r"(battery_meter_probe_entries) : "memory"); }
FM_ON(FM_BootSettings, battery_meter_probe_init);
