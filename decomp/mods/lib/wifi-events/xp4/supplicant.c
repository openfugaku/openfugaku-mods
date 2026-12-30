/* The supplicant logs "WPA: 4-Way Handshake failed - pre-shared key may be
 * incorrect" when the access point disassociates during the 4-way handshake
 * of a PSK network. On the X-T30 2.01 that log is the *second* wpa_msg call
 * of wpa_supplicant_event_disassoc (ordinal 2), not the first, and the
 * function is overlay bank 3 code: the patch waits for FM_PHASE_OVERLAYS so
 * the bank is mapped before its call site is replaced (SYMBOLS.md). The X70
 * body (../x70-110/supplicant.c) hooks the first call in the main image. */
#include "x70mod.h"

extern volatile unsigned int FM_wifiKeyRefusalCount;
extern void wpa_supplicant_event_disassoc(void);
extern void wpa_msg(void *wpa_s, int level, const char *text, ...);

static void key_refused(void *wpa_s, int level, const char *text)
{
    ++FM_wifiKeyRefusalCount;
    wpa_msg(wpa_s, level, text);
}
FM_HOOK_CALL(wpa_supplicant_event_disassoc, wpa_msg, 2, key_refused, FM_PHASE_OVERLAYS);
