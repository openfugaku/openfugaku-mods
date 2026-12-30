#include "include/x70_touch_stock_hold.h"

enum { NO_DECISION, GIVE_TO_STOCK, CLAIM_FOR_FOCAL, TOUCH_TASK_RESOLVING };

static int deadline_reached(unsigned int now, unsigned int deadline)
{
    return now - deadline < 0x80000000u;
}

void x70_touch_stock_hold_init(struct x70_touch_stock_hold *hold)
{
    *hold = (struct x70_touch_stock_hold){0};
}

static void clear(struct x70_touch_stock_hold *hold)
{
    hold->phase = X70_TOUCH_STOCK_HOLD_IDLE;
    __sync_synchronize();
    hold->identity = 0;
    hold->count = 0;
    hold->lifted = 0;
    (void)__sync_lock_test_and_set(&hold->decision, NO_DECISION);
}

static void forward_held(struct x70_touch_stock_hold *hold,
                         x70_touch_stock_emit emit, void *context)
{
    unsigned int i;
    for (i = 0; i < hold->count; ++i) emit(context, &hold->reports[i]);
    hold->count = 0;
}

int x70_touch_stock_hold_waiting(const struct x70_touch_stock_hold *hold)
{
    return hold->phase == X70_TOUCH_STOCK_HOLD_PENDING;
}

int x70_touch_stock_hold_decide(struct x70_touch_stock_hold *hold,
                                unsigned int identity, int claimed)
{
    unsigned int decision = claimed ? CLAIM_FOR_FOCAL : GIVE_TO_STOCK;
    __sync_synchronize();
    if (hold->phase != X70_TOUCH_STOCK_HOLD_PENDING || hold->identity != identity)
        return 0;
    if (!__sync_bool_compare_and_swap(&hold->decision, NO_DECISION, decision)) return 0;
    __sync_synchronize();
    if (hold->phase == X70_TOUCH_STOCK_HOLD_PENDING && hold->identity == identity) return 1;
    (void)__sync_bool_compare_and_swap(&hold->decision, decision, NO_DECISION);
    return 0;
}

void x70_touch_stock_hold_service(struct x70_touch_stock_hold *hold,
                                 int enabled, unsigned int now_ms,
                                 x70_touch_stock_emit emit, void *context)
{
    unsigned int decision;
    if (hold->phase != X70_TOUCH_STOCK_HOLD_PENDING) return;
    decision = hold->decision;
    if (decision == NO_DECISION) {
        if (enabled && !deadline_reached(now_ms, hold->deadline_ms)) return;
        if (__sync_bool_compare_and_swap(&hold->decision, NO_DECISION, GIVE_TO_STOCK))
            decision = GIVE_TO_STOCK;
        else
            decision = hold->decision;
    }
    if (decision != GIVE_TO_STOCK && decision != CLAIM_FOR_FOCAL) return;
    if (!__sync_bool_compare_and_swap(&hold->decision, decision, TOUCH_TASK_RESOLVING)) return;
    if (decision == GIVE_TO_STOCK) {
        forward_held(hold, emit, context);
        hold->phase = hold->lifted ? X70_TOUCH_STOCK_HOLD_IDLE :
                      X70_TOUCH_STOCK_HOLD_FORWARDING;
    } else {
        hold->count = 0;
        hold->phase = hold->lifted ? X70_TOUCH_STOCK_HOLD_IDLE :
                      X70_TOUCH_STOCK_HOLD_CLAIMED;
    }
    if (hold->phase == X70_TOUCH_STOCK_HOLD_IDLE) clear(hold);
}

int x70_touch_stock_hold_report(struct x70_touch_stock_hold *hold,
                                const struct TouchEvent *event,
                                unsigned int identity, int began, int enabled,
                                unsigned int now_ms, unsigned int timeout_ms,
                                x70_touch_stock_emit emit, void *context)
{
    x70_touch_stock_hold_service(hold, enabled, now_ms, emit, context);
    if (began && identity != hold->identity &&
        hold->phase != X70_TOUCH_STOCK_HOLD_IDLE) {
        if (hold->phase == X70_TOUCH_STOCK_HOLD_PENDING)
            x70_touch_stock_hold_service(hold, 0, now_ms, emit, context);
        clear(hold);
    }
    if (hold->phase == X70_TOUCH_STOCK_HOLD_PENDING) {
        if (identity != hold->identity) return 0;
        if (hold->count == X70_TOUCH_STOCK_HOLD_CAPACITY) {
            x70_touch_stock_hold_service(hold, 0, now_ms, emit, context);
            if (hold->phase == X70_TOUCH_STOCK_HOLD_CLAIMED) {
                if (!event->reserved_00) clear(hold);
                return 1;
            }
            return 0;
        }
        hold->reports[hold->count++] = *event;
        if (!event->reserved_00) hold->lifted = 1;
        return 1;
    }
    if (hold->phase == X70_TOUCH_STOCK_HOLD_CLAIMED) {
        if (identity != hold->identity) return 0;
        if (!event->reserved_00) clear(hold);
        return 1;
    }
    if (hold->phase == X70_TOUCH_STOCK_HOLD_FORWARDING) {
        if (identity != hold->identity) return 0;
        if (!event->reserved_00) clear(hold);
        return 0;
    }
    if (enabled && began && event->reserved_00) {
        hold->identity = identity;
        hold->deadline_ms = now_ms + timeout_ms;
        hold->reports[0] = *event;
        hold->count = 1;
        __sync_synchronize();
        hold->phase = X70_TOUCH_STOCK_HOLD_PENDING;
        return 1;
    }
    return 0;
}
