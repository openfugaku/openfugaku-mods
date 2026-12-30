/* Pure RAW development crop, turn and orientation helpers. */
#ifndef FM_RAW_CROP_H
#define FM_RAW_CROP_H

#include <stdint.h>

/* Crop of the next RAW developments, in 1/10000 of the source picture's width/height.
 * x=0,y=0,w=10000,h=10000 (or no request) means uncropped. */
struct FM_RawDevelopCrop {
    uint16_t x, y, w, h;
};

/* Pixel window for a crop request inside a width x height picture: width
 * rounded to a multiple of 16, height to 8, left rounded down to 8 and top
 * rounded down to 2, matching the X-T20 JPEG encoder's crop window. Returns 1
 * for a crop, 0 for uncropped or invalid input. */
struct FM_RawDevelopCropRect {
    uint16_t x, y, w, h;
};
int FM_RawDevelop_cropRect(const struct FM_RawDevelopCrop *crop, unsigned int width,
                           unsigned int height, struct FM_RawDevelopCropRect *rect);

/* Maps a crop given on the picture turned clockwise by quarter_turns (the
 * viewed picture) back to the unturned source picture, both in 1/10000 units.
 * Returns 1 and fills *source, or 0 for NULL, zero-size or out-of-range input. */
int FM_RawDevelop_turnRect(const struct FM_RawDevelopCrop *viewed, unsigned int quarter_turns,
                           struct FM_RawDevelopCrop *source);

/* Exif Orientation value (1..8) of a stored picture with own Exif orientation
 * `orientation` after turning the viewed picture clockwise by quarter_turns
 * (the mirror already applied in its pixels). Returns 0 for an invalid
 * orientation. */
unsigned int FM_RawDevelop_turnOrientation(unsigned int orientation,
                                           unsigned int quarter_turns_clockwise);

/* 1 when the left-right mirror as viewed is an up-down flip of the stored
 * sensor plane for this Exif orientation, 0 for a left-right flip of it. */
int FM_RawDevelop_turnMirrorVertical(unsigned int orientation);

#endif
