#include "fm_capture_crop.h"
#include "fm_aspect_bounds.h"

int FM_capture_crop_bounds(const struct FM_capture_crop *capture,
                           unsigned int frame_width, unsigned int frame_height,
                           struct FM_crop_rectangle *crop)
{
    struct FM_crop_rect r;
    if (!capture || !crop || !frame_width || !frame_height ||
        frame_width > 16384 || frame_height > 16384 ||
        !capture->zoom_numerator || !capture->zoom_denominator ||
        capture->zoom_numerator > 65535 || capture->zoom_denominator > 65535 ||
        capture->zoom_numerator > capture->zoom_denominator ||
        !capture->aspect_width || !capture->aspect_height ||
        capture->aspect_width > 65535 || capture->aspect_height > 65535) return 0;

    r.width = frame_width * capture->zoom_numerator / capture->zoom_denominator & ~1u;
    r.height = frame_height * capture->zoom_numerator / capture->zoom_denominator & ~1u;
    if (!r.width || !r.height) return 0;
    r.left = ((frame_width - r.width) / 2) & ~1u;
    r.top = ((frame_height - r.height) / 2) & ~1u;
    if ((capture->aspect_width != 3 || capture->aspect_height != 2) &&
        !FM_aspect_fit(&r, capture->aspect_width, capture->aspect_height, 2, 2))
        return 0;

    if (r.width == frame_width && r.height == frame_height) return 0;
    crop->left = (unsigned short)r.left;
    crop->top = (unsigned short)r.top;
    crop->right = (unsigned short)(r.left + r.width);
    crop->bottom = (unsigned short)(r.top + r.height);
    crop->width = (unsigned short)frame_width;
    crop->height = (unsigned short)frame_height;
    return 1;
}
