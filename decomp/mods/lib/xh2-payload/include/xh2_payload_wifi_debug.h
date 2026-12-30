#ifndef XH2_PAYLOAD_WIFI_DEBUG_H
#define XH2_PAYLOAD_WIFI_DEBUG_H
/* The Wi-Fi debug agent's switch (decomp/mods/wifi-debug), for the menu of the payload
 * that the agent starts. The agent passes its payload a longer copy of the loader's
 * services: base.size covers this struct and wifi_debug_version is set. The agent keeps
 * the switch on the SD card, so that it also holds for a payload without the menu. */
#include "xh2_payload.h"

#define XH2_PAYLOAD_WIFI_DEBUG_VERSION 0x44494657u /* "WFID" */

struct xh2_payload_wifi_debug_services {
    struct xh2_payload_services base;
    unsigned int wifi_debug_version, reserved;
    /* UI task only. Both null when the agent has no network to join. */
    int (*wifi_debug_on)(void);
    void (*set_wifi_debug)(int on); /* returns at once */
};

/* 0 without the agent, or without a network for it. */
static inline const struct xh2_payload_wifi_debug_services *
xh2_payload_wifi_debug(const struct xh2_payload_services *services)
{
    const struct xh2_payload_wifi_debug_services *x = (const struct xh2_payload_wifi_debug_services *)services;
    if (!services || services->size < sizeof(*x) || x->wifi_debug_version != XH2_PAYLOAD_WIFI_DEBUG_VERSION ||
        !x->wifi_debug_on || !x->set_wifi_debug)
        return 0;
    return x;
}
#endif
