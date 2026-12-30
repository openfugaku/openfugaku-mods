/* PC AUTO SAVE initializes the playback editor with a zero fill. Supply
 * defaults there, before the first draw. Stock still owns SET, BACK,
 * registration, and whether a successful connection is remembered. */
#include "x70mod.h"
#include "fm_event.h"
#include "../include/fm_wifi_setup.h"
#include "playback/engine/playback_engine_command_state.h"
#include <stddef.h>

extern struct playback_context playback_context;
extern int reset_playback_channel_four_cache(void);
extern int initialize_playback_channel_four(void);
extern int recover_playback_channel_four_selection(void);
extern void app_fill_bytes(void *, unsigned int, unsigned int);

enum { SCANNED = 2, TYPED = 3, WPA = 3, SET_KEY = 42 };
_Static_assert(offsetof(struct playback_context, selection_cache) == 0xd0cc, "AP");
_Static_assert(offsetof(struct playback_context, request_kind) == 0xd534, "key");
_Static_assert(offsetof(struct playback_context, selection_status) == 0xd549, "SSID");
_Static_assert(offsetof(struct playback_context, notification_buffer) == 0xd571, "password");

static void FM_Wifi_name(void *out, unsigned int value, unsigned int size)
{
    struct playback_context *p = &playback_context;
    app_fill_bytes(out, value, size);
    if (p->view_mode != TYPED || out != &p->selection_status || size != 32) return;
    FM_WifiSetupField_emit(&(struct FM_WifiSetupField){0, out, &p->selection_active});
    if (p->selection_active) p->request_kind = SET_KEY;
}
FM_HOOK_CALL(reset_playback_channel_four_cache, app_fill_bytes, 3, FM_Wifi_name);

static void FM_Wifi_password(void *out, unsigned int value, unsigned int size)
{
    struct playback_context *p = &playback_context;
    app_fill_bytes(out, value, size);
    if (out != p->notification_buffer || size != 63 || p->selection_cache.mode != WPA) return;
    const unsigned char *network;
    if (p->view_mode == SCANNED) network = p->selection_cache.payload.bytes;
    else if (p->view_mode == TYPED) network = (const unsigned char *)&p->selection_status;
    else return;
    FM_WifiSetupField_emit(&(struct FM_WifiSetupField){network, out, &p->message_pending});
    if (p->message_pending) p->request_kind = SET_KEY;
}
FM_HOOK_CALL(initialize_playback_channel_four, app_fill_bytes, 1, FM_Wifi_password);
FM_HOOK_CALL(recover_playback_channel_four_selection, app_fill_bytes, 1, FM_Wifi_password);
