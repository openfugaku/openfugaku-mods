#ifndef FM_MENU_STOCK_EVENTS_H
#define FM_MENU_STOCK_EVENTS_H

#include "fm_event.h"

/* A stock film or D-RANGE row was applied; the LUT engine may schedule work. */
struct FM_StockChoiceApplied {
    unsigned int setting;
    unsigned int key;
};
FM_EVENT(FM_StockChoiceApplied, FM_EVENT_TASK, "stock option apply task", FM_EVENT_MAY_SCHEDULE, 0);

/* Stock has put every setting of its still or movie menu back to its default: STILL MENU RESET, MOVIE MENU RESET, and
 * INITIALIZE, which runs both. Only a target that names stock's routine sends it (xpp/menu_reset.c). */
enum { FM_STOCK_MENU_STILL = 0, FM_STOCK_MENU_MOVIE = 1 };
struct FM_StockMenuReset {
    unsigned int menu;
};
FM_EVENT(FM_StockMenuReset, FM_EVENT_TASK, "ui task, after stock's reset", FM_EVENT_MAY_SCHEDULE, 0);

#endif
