/* X-T20 inlines disassociation into the supplicant event handler. The third
 * wpa_msg call logs a key refusal. */
#include "x70mod.h"

extern volatile unsigned int FM_wifiKeyRefusalCount;
extern void wpa_key_refusal_log_call(void);
extern void wpa_msg(void *supplicant, int level, const char *text, ...);

static void key_refused(void *supplicant, int level, const char *text)
{
    ++FM_wifiKeyRefusalCount;
    wpa_msg(supplicant, level, text);
}

FM_HOOK_BL(wpa_key_refusal_log_call, key_refused);
