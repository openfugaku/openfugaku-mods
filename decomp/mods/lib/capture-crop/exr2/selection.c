/* EXR II feature policy: all metadata writers consume the same committed crop. */
#include "fm_capture_crop_target.h"
#include "api.h"
#include <screen.h>
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"

image_aspect_ratio_t shape_aspect_ratio_current(void) __attribute__((weak));
int FM_capture_crop_raw_enabled(void) __attribute__((weak));

void FM_capture_crop_current(struct FM_capture_crop *capture)
{
    image_aspect_ratio_t aspect;
    unsigned int zoom;
    int native = FM_UI_INPUT(aspect);
    capture->zoom_numerator = capture->zoom_denominator = 1;
    /* Native JPEG zoom is available without the RAW compatibility feature. */
    if (FM_UI_INPUT(super_resolution_zoom) &&
        FM_UI_INPUT(super_resolution_zoom_step) >= 1 &&
        FM_UI_INPUT(super_resolution_zoom_step) <= 2 &&
        (FM_UI_INPUT(ccd_raw) == 0 ||
         (FM_UI_INPUT(ccd_raw) <= 2 && &FM_capture_crop_raw_enabled && FM_capture_crop_raw_enabled()))) {
        unsigned int width = conversion_lookup_value(0, 1);
        unsigned int margin = conversion_select_pair_limit(FM_UI_INPUT(super_resolution_zoom_step)) *
                              read_cfgdata_byte(0x254);
        if (margin < width) {
            capture->zoom_numerator = width - margin;
            capture->zoom_denominator = width;
        }
    }
    /* DIGITAL CROP (lib/picture-shape/exr2) on bodies without a stock
     * teleconverter: a further centered crop of pixels stock did not crop. */
    zoom = FM_capture_crop_digital_zoom();
    if (zoom > 100) {
        capture->zoom_numerator *= 100u;
        capture->zoom_denominator *= zoom;
    }
    aspect.width = native == 2 ? 16 : native == 3 ? 1 : 3;
    aspect.height = native == 2 ? 9 : native == 3 ? 1 : 2;
    if (&shape_aspect_ratio_current) aspect = shape_aspect_ratio_current();
    capture->aspect_width = aspect.width;
    capture->aspect_height = aspect.height;
}

/* No DIGITAL CROP unless the body wires lib/picture-shape/exr2. */
__attribute__((weak)) unsigned int FM_capture_crop_digital_zoom(void)
{
    return 100u;
}
