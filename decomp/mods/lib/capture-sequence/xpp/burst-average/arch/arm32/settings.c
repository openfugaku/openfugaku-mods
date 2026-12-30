/* The UI hands the record side a copy of all its live settings with every change.
 * Only that copy is changed, so nothing has to be put back, whatever ends the use. */
#include "x70mod.h"
#include "../../../../include/fm_burst_average.h"
#include "burst.h"
#include <string.h>

extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c,
                          unsigned int d);
extern void ui_setp_publish_after_apply(void);
extern char record_settings_copy_site[];

static void *hand_over(void *to, const void *from, unsigned int size)
{
    unsigned char *settings = memcpy(to, from, size), *focus = settings + XPP_RECORD_SETTINGS_FOCUS;
    if (FM_BurstAverage_wanted()) {
        settings[XPP_RECORD_SETTINGS_QUALITY] = XPP_RECORD_QUALITY_FINE;
        settings[XPP_RECORD_SETTINGS_RAW] = 0;
        settings[XPP_RECORD_SETTINGS_SHUTTER_TYPE] = XPP_RECORD_SHUTTER_ELECTRONIC;
        settings[XPP_RECORD_SETTINGS_BURST_RATE] = XPP_RECORD_BURST_RATE_5;
        /* One focus for the whole window: AF-C's areas become AF-S's. */
        if (*focus >= XPP_RECORD_FOCUS_AF_C && *focus < XPP_RECORD_FOCUS_AF_C + 4) *focus -= 4;
    }
    return to;
}
FM_HOOK_BL_SITE(record_settings_copy_site, hand_over);

void FM_BurstAverage_changed(void)
{
    ui_exe_record(0, 0, 0, 0, 0);
    ui_setp_publish_after_apply();
}
