/* X-T20 2.11: keep the mods' high DRAM when the USB diagnostic service attaches.
 *
 * Attaching (a cable, at any time) runs service_attach_fill 0x1581b68, which writes 0xffffffff
 * over the service's work area: service_fill_info[2] = 0x5522000, service_fill_bytes() =
 * 0x3320000, so 0x5522000..0x8842000. The bulk region, the playback arena and the still arena
 * are inside it. Attached during or after playback, the fill destroyed state in use.
 *
 * The attach path's own call fills everything except XPP_SERVICE_FILL_KEEP. Three service
 * commands also call the fill; those requests clear the area for their own data and stay stock.
 * Outside shooting, playback and their menus (updater, JIG, before the first mode) the stock
 * fill runs unchanged. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include "fm_hook.h"

extern const volatile unsigned char ui_mode;
extern unsigned int *const service_fill_info[];
extern unsigned int service_fill_bytes(void);
extern void service_attach_fill(void);
extern void stock_fill_words(unsigned int *to, unsigned int value, unsigned int words);
extern char service_attach_fill_call[];
extern volatile int bulk_zero_ready;

static const struct { unsigned int start, end; } keep[] = XPP_SERVICE_FILL_KEEP;

/* Attaches that kept the mods' ranges. */
volatile unsigned int FM_serviceFills;

void FM_ServiceFill_attach(void)
{
    unsigned int at = (unsigned int)service_fill_info[2];
    const unsigned int end = at + service_fill_bytes();
    if (!bulk_zero_ready || ui_mode < XPP_UI_MODE_REC || ui_mode > XPP_UI_MODE_SETUP_PLAY) {
        service_attach_fill();
        return;
    }
    for (unsigned int i = 0; i <= sizeof keep / sizeof keep[0] && at < end; ++i) {
        const int last = i == sizeof keep / sizeof keep[0];
        const unsigned int stop = last || keep[i].start > end ? end : keep[i].start;
        if (stop > at) stock_fill_words((unsigned int *)at, 0xffffffffu, (stop - at) / 4u);
        if (!last && keep[i].end > at) at = keep[i].end;
    }
    ++FM_serviceFills;
}
FM_HOOK_BL((unsigned int)service_attach_fill_call, FM_ServiceFill_attach);
