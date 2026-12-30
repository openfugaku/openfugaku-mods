/* A selected crop is framed whatever the camera's own aspect is; the capture crops 3:2 stills
 * only. Without a crop the camera's aspect is the picture's. */
#include "fm_picture_aspect_input.h"
#include "fm_picture_stock_ids.h"

bool FM_PictureShape_cropsAspect(void) { return crops_aspect(); }

bool FM_PictureShape_inStillMenu(void) { return true; }

struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected)
{
    return FM_PictureAspect_equal(selected, 3, 2) ? FM_PictureAspect_ofCamera(input_aspect[0]) : selected;
}
