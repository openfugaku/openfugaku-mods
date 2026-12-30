/* Host driver for metering/xpp/frame.c: a settable aspect ratio stands in for
 * the aspect-ratio mod's FM_capture_crop_current (weak in frame.c). */
#include "fm_capture_crop.h"

static unsigned int aspect_width = 3, aspect_height = 2;

void test_aspect(unsigned int width, unsigned int height)
{
    aspect_width = width;
    aspect_height = height;
}

void FM_capture_crop_current(struct FM_capture_crop *capture)
{
    capture->zoom_numerator = 1;
    capture->zoom_denominator = 1;
    capture->aspect_width = aspect_width;
    capture->aspect_height = aspect_height;
}
