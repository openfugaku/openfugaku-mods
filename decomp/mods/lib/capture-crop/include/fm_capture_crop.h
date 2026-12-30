#ifndef FM_CAPTURE_CROP_H
#define FM_CAPTURE_CROP_H

struct FM_capture_crop {
    unsigned int zoom_numerator, zoom_denominator, aspect_width, aspect_height;
};

struct FM_crop_rectangle {
    unsigned short left, top, right, bottom, width, height;
};

/* Return 1 with the crop rectangle, or 0 for invalid or uncropped geometry. */
int FM_capture_crop_bounds(const struct FM_capture_crop *capture,
                           unsigned int frame_width, unsigned int frame_height,
                           struct FM_crop_rectangle *crop);

#endif
