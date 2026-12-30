#ifndef FM_STOCK_DISPLAY_CORNERS_H
#define FM_STOCK_DISPLAY_CORNERS_H

#include <stdbool.h>

/* Move stock's status items into the free corners of the rear screen's
 * standard shooting display: the battery to the top right, the film
 * simulation to the bottom right and the digital focal length beside it. Each
 * item keeps stock's artwork, palette, blinking and visibility. Every other
 * layout and output stays stock.
 *
 * wanted is asked on stock's display task each time stock draws one of the
 * items. Call once, at boot. A body whose item places are not located has no
 * part that defines this. */
typedef bool (*FM_StockDisplayCornersWanted)(void);
void FM_StockDisplay_cornersMove(FM_StockDisplayCornersWanted wanted);

#endif
