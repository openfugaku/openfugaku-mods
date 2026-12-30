/* The camera's own aspect wins: a selection whose native aspect differs from the camera's (a
 * recalled custom setting, an older document) reads as the native 3:2, 16:9 or 1:1 until the
 * camera returns to it. */
#include "../../include/target/fm_picture_aspect_provider.h"

/* INPUT eAspect (target symbol): 1 3:2, 2 16:9, 3 1:1. */
extern volatile unsigned char input_aspect[];

bool FM_PictureShape_cropsAspect(void) { return true; }

/* INPUT eRecordMode (target symbol) in movie mode: 0x2c on the X-T3, a body with another value declares it. */
#ifndef XP4_RECORD_MODE_MOVIE
#define XP4_RECORD_MODE_MOVIE 0x2cu
#endif
extern volatile unsigned char input_record_mode;

bool FM_PictureShape_inStillMenu(void) { return input_record_mode != XP4_RECORD_MODE_MOVIE; }

struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected)
{
    return FM_PictureAspect_followCamera(selected, input_aspect[0]);
}

bool FM_PictureShape_stockDimensions(unsigned int size, struct FM_PictureAspect aspect,
                                     unsigned int *width, unsigned int *height)
{
    (void)size; (void)aspect; (void)width; (void)height;
    return false;
}
