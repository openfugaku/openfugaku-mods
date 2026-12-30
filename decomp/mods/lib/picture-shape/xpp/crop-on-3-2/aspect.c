/* Every selected crop, 16:9 and 1:1 included, uses the stock 3:2 INPUT aspect as its carrier.
 * A stock aspect change takes precedence until the native setting is back at 3:2. */
#include "fm_picture_aspect_input.h"
#include "fm_picture_stock_ids.h"

bool FM_PictureShape_cropsAspect(void) { return crops_aspect(); }

bool FM_PictureShape_inStillMenu(void) { return true; }

struct FM_PictureAspect FM_PictureShape_effectiveAspect(struct FM_PictureAspect selected)
{
    const unsigned int native = input_aspect[0];
    if ((native && native != FM_CAMERA_ASPECT_3_2) || !selected.width || !selected.height ||
        (!FM_PictureAspect_equal(selected, 3, 2) && !crops_aspect()))
        return FM_PictureAspect_ofCamera(native);
    return selected;
}
