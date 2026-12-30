/* X-Processor 5 batteries (NOTES.md). The battery task reads the capacity
 * registers of every slot through battery_capacity_refresh and keeps them in
 * RAM. The call hook lets stock do that, then copies the whole set on the same
 * task, before stock clears and rebuilds the slot flags. Readers get the copy. */
#include "api.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "batteries.h"

/* Only the place of the hooked call. */
extern void battery_state_refresh(void);

static struct FM_PowerXp5_Shared batteries;

FM_NOTICE_EVENT_DEFINE(FM_BatteryRefreshed)

static void refreshed(void)
{
    struct FM_PowerXp5_Cache cache;
    struct FM_PowerBatteries value;
    battery_capacity_refresh();
    if (battery_values_ready != 1)
        return;
    for (int i = 0; i < 3; ++i) {
        cache.attached[i] = battery_attached[i];
        cache.percent[i] = battery_percent[i];
        cache.full[i] = battery_full_mah[i];
        cache.remaining[i] = battery_remaining_mah[i];
        cache.health[i] = battery_health[i];
    }
    cache.usbPower = usb_vbus_present;
    cache.ticks = (uint32_t)tx_time_get();
    FM_PowerXp5_decode(&cache, &value);
    FM_PowerXp5_write(&batteries, &value);
    FM_BatteryRefreshed_emit();
}
FM_HOOK_CALL(battery_state_refresh, battery_capacity_refresh, 1, refreshed);

int FM_Power_batteries(struct FM_PowerBatteries *out)
{
    return FM_PowerXp5_read(&batteries, out);
}
