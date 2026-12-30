#ifndef XPP_OSD_OUTPUT_H
#define XPP_OSD_OUTPUT_H

#include "fm_event.h"

/* One stock output boundary, after publication composition and while the
 * VGLIB producer lock is held. Pixels are read-only to subscribers and remain
 * owned by stock. A retained capture must finish its bounded CPU copy before
 * returning; no USB, allocation, wait or stock call is permitted here. */
struct FM_XppOSDOutput {
    unsigned int mode, destination, width, height, composited;
};
FM_EVENT(FM_XppOSDOutput, FM_EVENT_TASK, "VGLIB producer lock", 0, 512);

#endif
