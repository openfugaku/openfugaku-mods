#ifndef FM_DEBUG_CONFIG_H
#define FM_DEBUG_CONFIG_H
/* B:\FFDB\XH2WIFI.CFG: lines of `name = value`, written by
 * tools/live_debug/wifi_setup.py, the last one "end". Any unknown, malformed or
 * missing line refuses the whole file, which leaves the network and mod payloads off. */
#include <stdint.h>

#include "fm_debug_platform.h"

#define FM_DEBUG_CONFIG_BYTES 1024u

typedef struct FM_DebugConfig {
    int network_on; /* the file asks for the network and names one */
    int payload_on; /* start mod payloads */
    uint8_t key[32];
    FM_DebugNetwork network;
    uint16_t port;
    uint32_t idle_minutes; /* without a client before the network goes off; 0: never */
} FM_DebugConfig;

/* No network, no payloads. */
void FM_DebugConfig_reset(FM_DebugConfig *config);
/* 0 when every line was understood; otherwise `config` is reset. */
int FM_DebugConfig_parse(FM_DebugConfig *config, const char *text, uint32_t bytes);
#endif
