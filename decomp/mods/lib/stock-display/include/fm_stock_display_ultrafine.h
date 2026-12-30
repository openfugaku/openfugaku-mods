#ifndef FM_STOCK_DISPLAY_ULTRAFINE_H
#define FM_STOCK_DISPLAY_ULTRAFINE_H

#include <stdbool.h>

/* Show ULTRAFINE where stock draws FINE: on the shooting display while
 * `taking` answers true, and in playback while `playing` does. Both run on
 * the display task, for each drawn quality item. A display whose items are
 * not located keeps stock's. */
void FM_StockDisplay_markUltrafine(bool (*taking)(void), bool (*playing)(void));

#endif
