/* The X100F leaves stock's aspect alone: every proportion is cropped from what it is set to. */
#include "../../include/fm_stock_picture_aspect.h"

bool FM_StockPictureAspect_offered(void) { return true; }

enum FM_StockAspectHolder FM_StockPictureAspect_holder(uint16_t width, uint16_t height)
{
    (void)width; (void)height;
    return FM_StockAspectHolder_SELECTION;
}

bool FM_StockPictureAspect_set(uint16_t width, uint16_t height)
{
    (void)width; (void)height;
    return true;
}
