/* The supplicant logs "4-Way Handshake failed - pre-shared key may be
 * incorrect" when the access point disassociates during the 4-way handshake
 * of a PSK network. That log call, the first wpa_msg in
 * wpa_supplicant_event_disassoc, counts the refusal and still logs. */
#include "x70mod.h"

extern volatile unsigned int FM_wifiKeyRefusalCount;
/* wpa_supplicant_event_disassoc, a static in supplicant_events.c. */
extern void fm_wifi_supplicant_disassoc(void);
extern void wpa_msg(void *wpa_s, int level, const char *text, ...);

static void key_refused(void *wpa_s, int level, const char *text)
{
    ++FM_wifiKeyRefusalCount;
    wpa_msg(wpa_s, level, text);
}
FM_HOOK_CALL(fm_wifi_supplicant_disassoc, wpa_msg, 1, key_refused);
