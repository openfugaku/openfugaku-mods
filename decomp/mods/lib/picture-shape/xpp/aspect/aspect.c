/* The camera's own aspect wins: 16:9 and 1:1 are stock's, and every other proportion is
 * cropped from its 3:2 picture. */
#include "fm_picture_aspect_input.h"
#include "fm_picture_stock_ids.h"

bool FM_PictureShape_cropsAspect(void) { return crops_aspect(); }

bool FM_PictureShape_inStillMenu(void) { return true; }

struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected)
{
    return FM_PictureAspect_followCamera(selected, input_aspect[0]);
}
