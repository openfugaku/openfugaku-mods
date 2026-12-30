/* Private to the stock-display platform parts: stock's display updates,
 * counted where the update part sees each one end. */
#ifndef FM_STOCK_DISPLAY_XP5_UPDATE_H
#define FM_STOCK_DISPLAY_XP5_UPDATE_H

#include <stdint.h>

/* How many display updates stock has finished since the mod was installed;
 * the count advances just before FM_StockDisplay_updateEnd runs. For a part
 * that has to tell the items of one update from those of the next. From any
 * task. */
uint32_t FM_StockDisplayXp5_updates(void);

#endif
