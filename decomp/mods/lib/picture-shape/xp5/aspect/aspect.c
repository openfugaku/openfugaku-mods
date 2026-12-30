#include "../../include/fm_picture_aspect.h"

bool FM_PictureShape_cropsAspect(void) { return true; }

bool FM_PictureShape_inStillMenu(void) { return true; }

struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected)
{
    return selected;
}

bool FM_PictureShape_stockDimensions(unsigned int size, struct FM_PictureAspect aspect,
                                     unsigned int *width, unsigned int *height)
{
    (void)size; (void)aspect; (void)width; (void)height;
    return false;
}
