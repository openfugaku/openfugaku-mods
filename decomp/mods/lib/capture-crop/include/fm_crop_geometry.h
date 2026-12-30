#ifndef FM_CROP_GEOMETRY_H
#define FM_CROP_GEOMETRY_H

#include <stdint.h>

/* Display and capture each borrow a selection for one frame. Zoom and squeeze are in
 * hundredths, the inset in thousandths of picture width. */
struct FM_CaptureFormatsGeometry {
    uint16_t aspect_width, aspect_height, zoom, desqueeze;
    uint8_t matte_border, matte_luma;
};

#endif
