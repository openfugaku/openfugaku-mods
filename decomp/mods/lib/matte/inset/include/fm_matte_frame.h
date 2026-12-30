#ifndef FM_MATTE_FRAME_H
#define FM_MATTE_FRAME_H

#include "fm_crop_composition.h"
#include <stdbool.h>
#include <stdint.h>

/* Where MATTE puts the photo and its border when there is no memory for a larger picture: the picture is scaled down in
 * its own memory (fm_matte_inset.h) and the border takes the room that leaves. The saved file is then the window (the
 * photo and its border), cut out of the memory the picture had.
 *
 * In every layout `picture` is the picture as it was developed, `window` what is saved and
 * `photo` the scaled picture inside it. */

enum { FM_MATTE_FRAME_MAX_PERCENT = 25, FM_MATTE_FRAME_MAX_SIDE = 8192 };

/* The layout of a border of `percent` hundredths of the photo's longer side (the photo as it
 * appears inside the border) around a width x height picture. The window is as large as fits
 * the picture's memory, its width a multiple of 16 and its height of 8, its left edge a
 * multiple of 8, as the JPEG encoder takes them.
 *
 * ratio_width 0: the border is the same number of pixels on all four sides, and the photo keeps
 * its proportions to within two rows. Otherwise the window has that ratio and `percent` is the
 * narrowest border; the photo is centered, so two sides get more.
 *
 * False for no border, an unusable picture and a border that leaves no picture. */
bool FM_MatteFrame_plan(uint32_t width, uint32_t height, uint32_t percent, uint32_t ratio_width,
                        uint32_t ratio_height, struct FM_crop_layout *out);

/* The layout of a border that keeps the picture's proportions: `percent` hundredths of the photo's width left and right,
 * and of its height above and below. The window is the whole picture, down to the encoder's steps. The photo is as wide
 * as that asks for, or up to 8 pixels more or less, where its height comes within half a row of the picture's
 * proportions. False as above. */
bool FM_MatteFrame_scaled(uint32_t width, uint32_t height, uint32_t percent, struct FM_crop_layout *out);

/* A border around a picture that keeps its size: `window` is larger than `picture` and starts at 0, 0, and `photo` is the
 * picture's place in it. The border is `percent` hundredths of the picture's width left and right and of its height above
 * and below (as_photo), or of its longer side on all four; a ratio then widens one pair. Opposite borders are equal, in steps
 * of 8 columns and 4 rows, so that the window has the encoder's steps and the photo starts where the resize engine can write;
 * and the window's width is a multiple of 32, for a decoder at half size. False as above, and for a picture that is not in the
 * encoder's steps itself. */
bool FM_MatteFrame_around(uint32_t width, uint32_t height, uint32_t percent, bool as_photo, uint32_t ratio_width,
                          uint32_t ratio_height, struct FM_crop_layout *out);

/* The same layout in a small copy of the plane (a thumbnail): the frame holds the whole plane
 * scaled to its width or height and centered. `saved` is the part of the plane the layout
 * belongs to. The window is centered in the frame, as large as it can be without enlarging the
 * photo; what lies outside it is not part of the saved picture. */
bool FM_MatteFrame_small(const struct FM_crop_layout *layout, struct FM_crop_rect saved, uint32_t plane_width,
                         uint32_t plane_height, uint32_t frame_width, uint32_t frame_height,
                         struct FM_crop_layout *out);

/* The layout of a border around a picture whose saved size stays: the window is the whole of `canvas`, and one factor scales
 * the photo. The border is `border` thousandths of canvas.width, rounded to an even pixel count, or more, on every side.
 * False when the canvas has no room for it: the photo keeps at least 2 x 2 pixels. */
bool FM_MatteFrame_canvas(struct FM_crop_rect canvas, uint32_t border, struct FM_crop_layout *out);

#endif
