#ifndef FM_STOCK_DISPLAY_STYLE_H
#define FM_STOCK_DISPLAY_STYLE_H

/* The style of the display stock is drawing, for a mod that adds a mark of
 * its own to that display. */

#include "fm_stock_display.h"

/* The color of stock's own indicators on a display that has a style of its
 * own. The viewfinder's Classic Display draws its readouts in one color, and
 * a mark a mod adds to that display takes the color from here in place of
 * its usual one. Returns 1 and the color while the display stock drew last
 * is such a display (stock drew that display's own item in its last display
 * update or in the one under way); 0 on every other display, color
 * untouched. From any task. */
int FM_StockDisplay_styleColor(struct FM_StockDisplayColor *color);

#endif
