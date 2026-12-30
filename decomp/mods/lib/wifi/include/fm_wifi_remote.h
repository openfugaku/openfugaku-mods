#ifndef FM_WIFI_REMOTE_H
#define FM_WIFI_REMOTE_H
#include "fm_event.h"

/* Synchronous policy query on the network, playback or stream task.
 * Subscribers must be stateless and may only set *select for this mode. */
struct FM_WifiRemoteRequest {
    unsigned client_mode;
    unsigned *select;
};
FM_EVENT(FM_WifiRemoteRequest, FM_EVENT_TASK, "PC Auto Save service selection", 0, 0);
#endif
