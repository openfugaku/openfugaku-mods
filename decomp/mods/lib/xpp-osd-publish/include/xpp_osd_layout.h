#ifndef XPP_OSD_LAYOUT_H
#define XPP_OSD_LAYOUT_H

#include "fm_event.h"

/* The X-T4 is about to lay its picture memory out anew: for movie, panorama or RAW CONVERSION, or back for stills. Stock's
 * list of lent picture memory has to be empty then, so whoever still holds some for a photo that never came gives it back
 * now. Delivered on stock's capture task, in front of every change, with nothing locked. */
struct FM_XppOSDLayoutChanging { unsigned int layout; };        /* stock's number of the next one */
FM_EVENT(FM_XppOSDLayoutChanging, FM_EVENT_TASK, "none", FM_EVENT_MAY_BLOCK, 0);

#endif
