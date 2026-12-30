#ifndef FM_LUTS_EVENTS_H
#define FM_LUTS_EVENTS_H

#include "fm_event.h"

/* The product unpinned a live-effects table revision. The live-effects
 * renderer releases its pin synchronously in this event. */
struct FM_Lv3dProductUnpinned {
    unsigned int reserved;
};
FM_EVENT(FM_Lv3dProductUnpinned, FM_EVENT_TASK, "live-view render task", 0, 0);

#endif
