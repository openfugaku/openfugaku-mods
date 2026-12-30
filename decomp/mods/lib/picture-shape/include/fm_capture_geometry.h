#ifndef FM_CAPTURE_GEOMETRY_H
#define FM_CAPTURE_GEOMETRY_H

#include <stdint.h>
#include "fm_event.h"

#include "fm_crop_geometry.h"

struct FM_CaptureFormatsQuery { struct FM_CaptureFormatsGeometry *selection; };
FM_EVENT(FM_CaptureFormatsQuery, FM_EVENT_TASK, "display or still processing", 0, 0);

struct FM_CaptureFormatsGeometry FM_CaptureFormats_geometry(void);

#endif
