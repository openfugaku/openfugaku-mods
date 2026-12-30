#ifndef X70_TOUCH_STOCK_HOLD_H
#define X70_TOUCH_STOCK_HOLD_H

#include "platform/osal/osal_dispatch_callback_state.h"

#define X70_TOUCH_STOCK_HOLD_CAPACITY 16u

enum x70_touch_stock_hold_phase {
    X70_TOUCH_STOCK_HOLD_IDLE,
    X70_TOUCH_STOCK_HOLD_PENDING,
    X70_TOUCH_STOCK_HOLD_CLAIMED,
    X70_TOUCH_STOCK_HOLD_FORWARDING,
};

struct x70_touch_stock_hold {
    struct TouchEvent reports[X70_TOUCH_STOCK_HOLD_CAPACITY];
    volatile unsigned int identity;
    unsigned int deadline_ms;
    unsigned int count;
    volatile unsigned int phase;
    unsigned int lifted;
    volatile unsigned int decision;
};

typedef void (*x70_touch_stock_emit)(void *context, const struct TouchEvent *event);

void x70_touch_stock_hold_init(struct x70_touch_stock_hold *hold);
/* Returns 1 when the touch-task report is withheld, otherwise 0. The caller
 * forwards a report that returns 0 to stock on the touch task. */
int x70_touch_stock_hold_report(struct x70_touch_stock_hold *hold,
                                const struct TouchEvent *event,
                                unsigned int identity, int began, int enabled,
                                unsigned int now_ms, unsigned int timeout_ms,
                                x70_touch_stock_emit emit, void *context);
/* The UI task decides only a matching pending contact. Returns 1 if accepted. */
int x70_touch_stock_hold_decide(struct x70_touch_stock_hold *hold,
                                unsigned int identity, int claimed);
/* Run on the touch task. It replays unclaimed reports in order on decision,
 * disable or deadline, and discards claimed reports. */
void x70_touch_stock_hold_service(struct x70_touch_stock_hold *hold,
                                 int enabled, unsigned int now_ms,
                                 x70_touch_stock_emit emit, void *context);
int x70_touch_stock_hold_waiting(const struct x70_touch_stock_hold *hold);

#endif
