#ifndef FM_STOCK_DISPLAY_STATUS_H
#define FM_STOCK_DISPLAY_STATUS_H

#include <stdint.h>

/* Show an icon of a mod's own among the status icons of stock's shooting
 * display, in the place this body leaves free beside its photometry icon,
 * while the display is shown and no menu covers it. resource names 36x36
 * artwork; 0 shows none. The icon follows stock's next draw of its display.
 * On X-Processor 4, whose display draws no stored artwork, resource is the
 * address of the levels lib/stock-display/status_levels.py makes of the
 * drawing: FM_STATUS_ICON_SIZE squared, two a byte, the left one low.
 * One icon at a time: the last call stands. */
enum { FM_STATUS_ICON_SIZE = 36 };
void FM_StockDisplay_setStatusIcon(uint32_t resource);

#endif
