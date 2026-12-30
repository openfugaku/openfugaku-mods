/* The answer lib/capture-crop/exr2 takes when it selects the crop its RAF and
 * MakerNote writers record. */
#include "../../include/fm_raw_zoom.h"
#include "fm_capture_crop_target.h"
#include "fm_event.h"

FM_EVENT_DEFINE(FM_RawZoomQuery);

int FM_capture_crop_raw_enabled(void)
{
    bool carried = false;
    FM_RawZoomQuery_emit(&(struct FM_RawZoomQuery){&carried});
    return carried;
}
