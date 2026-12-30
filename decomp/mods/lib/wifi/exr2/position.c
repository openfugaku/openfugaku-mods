#include "../include/fm_wifi_location.h"
#include "drivers/gps/gps_service_state.h"
#include "drivers/rtc/calendar_context.h"
#include <string.h>

extern int dispatch_wait_reserved_timed(unsigned, int);
extern int dispatch_signal_reserved_wait(unsigned);
extern void calendar_read_wrapper(struct calendar_fields *);
extern void settings_refresh_timer_callback(void);

int FM_WifiLocation_enabled(void)
{
    return gps_state.mode == 1 && gps_state.kind == 1 && gps_state.ready;
}

/* Follow gps_refresh_coordinates after validation. Serialize with
 * settings_dispatch_request, without replacing the stock reader or touching
 * the playback network overlay. The position task parses and publishes
 * the snapshot on 0x6303 and continues to apply its normal aging rules. */
int FM_WifiLocation_publish(const char coordinates[72])
{
    struct calendar_fields received;
    if (!FM_WifiLocation_enabled()) return 0;
    calendar_read_wrapper(&received);
    if (dispatch_wait_reserved_timed(0x66, -1)) return 0;
    int enabled = FM_WifiLocation_enabled();
    if (enabled) {
        memcpy(gps_state.snapshot, coordinates, sizeof gps_state.snapshot);
        memcpy(gps_state.date, &received, sizeof gps_state.date);
    }
    if (dispatch_signal_reserved_wait(0x66) || !enabled) return 0;
    settings_refresh_timer_callback();
    return 1;
}
