#ifndef FM_STOCK_ROW_STATUS_H
#define FM_STOCK_ROW_STATUS_H

#include "fm_event.h"

/* Stock's per-row choice test answers 0 or 1 for a shown row, 2 for a grayed
 * row and 3 for a hidden one; the list stepper skips every row of 2 or more. */
#define FM_STOCK_ROW_HIDDEN 3

/* One row of a stock list, delivered where stock decides what the list shows:
 * the list's setting, the row's choice key and the answer so far. A subscriber
 * changes `status` only for the settings it owns. */
struct FM_StockRowStatus {
    unsigned int setting;
    unsigned int key;
    unsigned int *status;
};

FM_EVENT(FM_StockRowStatus, FM_EVENT_TASK, "stock menu list", FM_EVENT_MAY_SCHEDULE, 0);

#endif
