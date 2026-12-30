/* The selection is the proportion stills are taken at, and the next still reads it. */
#include "../../include/fm_stock_picture_aspect.h"

static const struct FM_StockAspectOwner *owner;

void FM_StockPictureAspect_bind(const struct FM_StockAspectOwner *selection) { owner = selection; }

void FM_StockPictureAspect_applied(uint16_t ratio[2])
{
    if (owner && owner->selected(ratio)) return;
    ratio[0] = 3;
    ratio[1] = 2;
}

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
