#ifndef FM_STOCK_ASPECT_H
#define FM_STOCK_ASPECT_H

#include <stdint.h>

#include "fm_event.h"

/* Stock is about to take a still aspect into use: the code it was asked for,
 * the code to use, and the address `ui_aspect_apply` returns to, which tells
 * which of stock's paths asks. A subscriber that writes another code must have
 * that code's sizes and display records ready when it returns. */
struct FM_StockAspectApply {
    unsigned int requested;
    unsigned int *code;
    uint64_t caller;
};

FM_EVENT(FM_StockAspectApply, FM_EVENT_TASK, "stock aspect apply", FM_EVENT_MAY_SCHEDULE, 0);

#endif
