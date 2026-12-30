#include "fm_wifi_events.h"

/* Written on the supplicant's task, read by the joining one. */
volatile unsigned int FM_wifiKeyRefusalCount;

unsigned int FM_wifiKeyRefusals(void)
{
    return FM_wifiKeyRefusalCount;
}
