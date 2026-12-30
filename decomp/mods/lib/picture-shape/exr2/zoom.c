/* DIGITAL CROP's factor for lib/capture-crop/exr2 and lib/shaped-capture:
 * the zoom FM_CaptureFormatsQuery selects, in hundredths, 100 for none. */
#include "../include/fm_capture_geometry.h"
#include "fm_capture_crop_target.h"

unsigned int FM_capture_crop_digital_zoom(void)
{
    unsigned int zoom = FM_CaptureFormats_geometry().zoom;
    return zoom > 100u && zoom <= 1000u ? zoom : 100u;
}
