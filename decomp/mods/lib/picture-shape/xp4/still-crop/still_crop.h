/* A still cropped to the selected proportion on the X-Processor 4. */
#ifndef FM_XP4_STILL_CROP_H
#define FM_XP4_STILL_CROP_H

#include "../../include/fm_picture_aspect.h"
#include "../include/fm_still_preview_frame.h"
#include "fm_still_passes.h"

/* The first words of the JPEG encoder's descriptor (jpeg_encoder_program): source pitch in
 * pixels, window origin and size. */
struct aspect_encoder_window { unsigned int pitch, x, y, width, height; };
/* Narrows a full-frame window over a stock 3:2 still to the ratio's centered crop, keeping the
 * pitch. 1 when it changed the window; 0 for other sizes, offset windows and 3:2. */
int aspect_crop_window(struct aspect_encoder_window *window, struct FM_PictureAspect ratio);
/* The same window as lib/xpp-still's source crop (left, top, width, height) of a plane of this
 * size at the offset (x, y); 1 exactly when aspect_crop_window would change the window. */
int aspect_crop_source(unsigned int x, unsigned int y, unsigned int width, unsigned int height,
                       struct FM_PictureAspect ratio, FM_StillRect *crop);
/* Narrows the full-frame window of the preview, whose 3:2 picture is letterboxed, to the
 * ratio's centered full-width crop of that picture. 1 when it changed the window; 0 for other
 * windows, 3:2 and ratios narrower than 3:2, whose preview stays stock. */
int aspect_crop_preview(struct aspect_encoder_window *window, struct FM_PictureAspect ratio);
/* The cropped size for pixel dimensions that hold a stock 3:2 still size; 1 when it changed them. */
int aspect_crop_dimensions(unsigned int *width, unsigned int *height, struct FM_PictureAspect ratio);
/* A RAF aspect hint {height, width} that holds the stock 3:2 {2, 3} takes the added ratio's
 * reduced pair; 1 when it changed. */
int aspect_crop_hint(unsigned short *hint, struct FM_PictureAspect ratio);

#endif
