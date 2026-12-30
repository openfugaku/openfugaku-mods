#include "fm_aspect_bounds.h"
#include "fm_aspect_preview.h"

int FM_AspectPreview_crop(struct FM_StillJpegDescriptor *descriptor,
                          struct FM_PictureAspect ratio)
{
    struct FM_crop_rect bounds;
    if (!FM_aspect_bounds(&bounds, ratio.width, ratio.height, 320, 208, 16, 8)) return 0;
    descriptor->x = bounds.left & ~7u;
    descriptor->y = 15 + bounds.top;
    descriptor->width = bounds.width;
    descriptor->height = bounds.height;
    return 1;
}

/* The body crops wherever stock hands the encoder a main picture. */
bool FM_StillCrop_inRec(void) { return true; }
bool FM_StillCrop_taking(void) { return true; }
bool FM_StillCrop_recordsRaf(void) { return true; }
bool FM_StillCrop_needsExif(void) { return false; }
