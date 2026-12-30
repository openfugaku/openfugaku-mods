#ifndef FM_RAW_ZOOM_H
#define FM_RAW_ZOOM_H

#include <stdbool.h>
#include "fm_event.h"

/* A picture with a RAW file is taken with stock's digital teleconverter on.
 * A subscriber sets `*carried` to have the RAW file record the teleconverter's
 * window as its suggested crop, and its preview the crop's tags; the RAW
 * pixels stay whole. */
struct FM_RawZoomQuery {
    bool *carried;
};
FM_EVENT(FM_RawZoomQuery, FM_EVENT_TASK, "still processing", 0, 0);

#endif
