#ifndef FM_ASPECT_PREVIEW_H
#define FM_ASPECT_PREVIEW_H
#include "../../../include/fm_picture_aspect.h"
#include "fm_jpeg_input.h"
#include "fm_still_passes.h"

/* The selected target owns preview geometry and any temporary encoder source. */
int FM_AspectPreview_crop(struct FM_StillJpegDescriptor *descriptor,
                          struct FM_PictureAspect ratio);

/* When the body crops, given by the same source: whether it is in REC, whether a still is being
 * taken that can be cropped, whether the shot's RAF takes the ratio, and whether a picture whose
 * EXIF size was not found stays whole. */
bool FM_StillCrop_inRec(void);
bool FM_StillCrop_taking(void);
bool FM_StillCrop_recordsRaf(void);
bool FM_StillCrop_needsExif(void);
/* The part of a primary window at (x, y) that the encoder will save, relative to it; false when all of it is. */
bool FM_StillCrop_savedWindow(uint32_t x, uint32_t y, uint32_t width, uint32_t height, FM_StillRect *saved);
#endif
