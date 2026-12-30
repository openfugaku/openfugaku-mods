#ifndef FM_STOCK_DISPLAY_REC_ICON_H
#define FM_STOCK_DISPLAY_REC_ICON_H

/* An icon of stock's shooting display drawn as another icon, for a filter whose mod adds a value stock's display
 * does not know: stock draws the icon of the value the mod's one stands on. Only xp4/ implements it. */
#include "fm_stock_display.h"

/* The icon id (0xff000000 + n) of `packet` while stock draws the shooting display with no menu open. 0 for any
 * other packet and at any other time, which a filter forwards unchanged. */
uint32_t FM_StockDisplay_recIcon(const void *packet);

/* Continue with `icon` in place of the packet's own, in the same box. */
void FM_StockDisplay_nextIcon(const void *packet, const struct FM_StockDisplayChain *next, uint32_t icon);

/* The same for an icon of another shape: drawn `width` wide, its left edge `left` from that of the packet's box. */
void FM_StockDisplay_nextIconWithin(const void *packet, const struct FM_StockDisplayChain *next, uint32_t icon,
                                    int left, unsigned int width);

#endif
