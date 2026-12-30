#include "fm_capture_geometry.h"

FM_EVENT_DEFINE(FM_CaptureFormatsQuery);

struct FM_CaptureFormatsGeometry FM_CaptureFormats_geometry(void)
{
    struct FM_CaptureFormatsGeometry value = {.zoom = 100, .desqueeze = 100};
    FM_CaptureFormatsQuery_emit(&(struct FM_CaptureFormatsQuery){&value});
    return value;
}
