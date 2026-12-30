#ifndef FM_STOCK_FOCAL_LENGTH_NAMES_H
#define FM_STOCK_FOCAL_LENGTH_NAMES_H

#include <stdbool.h>

/* Names for the row stock's own menu lists its digital teleconverter with, and for the row's
 * OFF choice, without and with the wide conversion lens. Stock's text stands while `shown` is
 * false. One owner, set before stock's menu is bound. */
struct FM_StockFocalLengthNames {
    const char *row, *native, *native_wide;
    bool (*shown)(void);
};
void FM_StockFocalLengthNames_set(const struct FM_StockFocalLengthNames *names);
/* `shown` changed its answer. */
void FM_StockFocalLengthNames_refresh(void);

#endif
