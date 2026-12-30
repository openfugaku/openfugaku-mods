/* Host adapter: Mach-O has no "fm_ev_*" sections, so a subscription is a
 * plain function pointer the driver calls. */
#ifndef CUSTOM_SETTINGS_HOST_FM_EVENT_H
#define CUSTOM_SETTINGS_HOST_FM_EVENT_H
#include_next "fm_event.h"
#undef FM_ON
#define FM_ON(event, fn) void (*const event##_##fn)(void) = fn
#endif
