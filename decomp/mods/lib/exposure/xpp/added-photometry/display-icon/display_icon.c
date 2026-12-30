/* X-Processor 4: HIGHLIGHT and RAW HIGHLIGHT on the shooting display. Both stand on MULTI, whose metering icon stock
 * draws; ../rows.c's xpp_menu_stock_rec_icon names the mod's icon for it, as lib/menu asks it on the X-Processor Pro. */
#include "fm_stock_display_rec_icon.h"
#include "x70mod.h"

unsigned int xpp_menu_stock_rec_icon(unsigned int stock_resource, unsigned int width, unsigned int height);

/* An icon id has one shape here whatever its box (the standard display's is 30x25, and 50x41 with large indicators),
 * so the mapper is asked with the box it knows the id by. */
static uint32_t metering_icon(uint32_t stock)
{
    if (stock == XPP_HIGHLIGHT_INFO_MULTI_ICON) return xpp_menu_stock_rec_icon(stock, 60, 30);
    return stock == XPP_HIGHLIGHT_REC_LCD_MULTI_ICON ? xpp_menu_stock_rec_icon(stock, 30, 25) : 0;
}

static void metering_rec_icon(void *packet, const struct FM_StockDisplayChain *next)
{
    const uint32_t icon = metering_icon(FM_StockDisplay_recIcon(packet));
    if (icon)
        FM_StockDisplay_nextIcon(packet, next, icon);
    else
        FM_StockDisplay_next(packet, next);
}
FM_STOCK_DISPLAY_FILTER(200, metering_rec_icon);
