#ifndef FM_STOCK_DISPLAY_RANGE_H
#define FM_STOCK_DISPLAY_RANGE_H

#include <stdbool.h>

/* While on, the shooting display's dynamic range icon says D RANGE PRIORITY
 * in place of the range stock chose. A body whose icon is not located keeps
 * stock's. */
void FM_StockDisplay_showRangePriority(bool on);

#endif
