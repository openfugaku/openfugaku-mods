#include <assert.h>
#include <string.h>
#include "../touch/include/x70_touch_stock_hold.h"

struct stock_log {
    unsigned int count;
    struct TouchEvent events[8];
};

static struct TouchEvent report(unsigned int kind, unsigned int identity,
                                unsigned int contacts, unsigned int marker)
{
    struct TouchEvent event = {0};
    event.reserved_00 = (unsigned char)contacts;
    event.kind = (unsigned char)marker;
    event.contacts[0].contact_code = (int)identity;
    event.contacts[0].active = contacts != 0;
    event.contacts[0].x = (unsigned short)kind;
    return event;
}

static void stock_emit(void *context, const struct TouchEvent *event)
{
    struct stock_log *log = context;
    assert(log->count < 8);
    log->events[log->count++] = *event;
}

static void send_report(struct x70_touch_stock_hold *hold, struct stock_log *log,
                        const struct TouchEvent *event, unsigned int identity,
                        int began, int enabled, unsigned int now_ms)
{
    if (!x70_touch_stock_hold_report(hold, event, identity, began, enabled,
                                     now_ms, 100, stock_emit, log))
        stock_emit(log, event);
}

static void claimed_touch_stays_out_of_stock(void)
{
    struct x70_touch_stock_hold hold;
    struct stock_log log = {0};
    struct TouchEvent down = report(10, 7, 1, 1);
    struct TouchEvent move = report(20, 7, 1, 2);
    struct TouchEvent up = report(20, 7, 0, 3);
    x70_touch_stock_hold_init(&hold);
    send_report(&hold, &log, &down, 7, 1, 1, 10);
    send_report(&hold, &log, &move, 7, 0, 1, 20);
    assert(x70_touch_stock_hold_decide(&hold, 7, 1));
    x70_touch_stock_hold_service(&hold, 1, 21, stock_emit, &log);
    assert(log.count == 0);
    assert(hold.phase == X70_TOUCH_STOCK_HOLD_CLAIMED);
    send_report(&hold, &log, &move, 7, 0, 1, 30);
    send_report(&hold, &log, &up, 7, 0, 1, 40);
    assert(log.count == 0);
    assert(hold.phase == X70_TOUCH_STOCK_HOLD_IDLE);
    assert(!x70_touch_stock_hold_decide(&hold, 7, 0));
}

static void unclaimed_reports_replay_in_order_then_flow(void)
{
    struct x70_touch_stock_hold hold;
    struct stock_log log = {0};
    struct TouchEvent down = report(10, 11, 1, 1);
    struct TouchEvent first_move = report(20, 11, 1, 2);
    struct TouchEvent second_move = report(30, 11, 1, 3);
    struct TouchEvent up = report(30, 11, 0, 4);
    x70_touch_stock_hold_init(&hold);
    send_report(&hold, &log, &down, 11, 1, 1, 10);
    send_report(&hold, &log, &first_move, 11, 0, 1, 20);
    assert(x70_touch_stock_hold_decide(&hold, 11, 0));
    x70_touch_stock_hold_service(&hold, 1, 21, stock_emit, &log);
    assert(log.count == 2);
    assert(log.events[0].kind == 1 && log.events[0].contacts[0].x == 10);
    assert(log.events[1].kind == 2 && log.events[1].contacts[0].x == 20);
    assert(hold.phase == X70_TOUCH_STOCK_HOLD_FORWARDING);
    send_report(&hold, &log, &second_move, 11, 0, 1, 30);
    send_report(&hold, &log, &up, 11, 0, 1, 40);
    assert(log.count == 4);
    assert(log.events[2].kind == 3 && log.events[2].contacts[0].x == 30);
    assert(log.events[3].kind == 4 && log.events[3].reserved_00 == 0);
    assert(hold.phase == X70_TOUCH_STOCK_HOLD_IDLE);
}

static void deadline_releases_reports_and_rest_of_touch(void)
{
    struct x70_touch_stock_hold hold;
    struct stock_log log = {0};
    struct TouchEvent down = report(10, 15, 1, 5);
    struct TouchEvent first_move = report(20, 15, 1, 6);
    struct TouchEvent second_move = report(30, 15, 1, 7);
    struct TouchEvent up = report(30, 15, 0, 8);
    x70_touch_stock_hold_init(&hold);
    send_report(&hold, &log, &down, 15, 1, 1, 100);
    send_report(&hold, &log, &first_move, 15, 0, 1, 110);
    x70_touch_stock_hold_service(&hold, 1, 199, stock_emit, &log);
    assert(log.count == 0);
    assert(x70_touch_stock_hold_waiting(&hold));
    x70_touch_stock_hold_service(&hold, 1, 200, stock_emit, &log);
    assert(log.count == 2);
    assert(!x70_touch_stock_hold_decide(&hold, 15, 1));
    assert(log.events[0].kind == 5 && log.events[0].contacts[0].x == 10);
    assert(log.events[1].kind == 6 && log.events[1].contacts[0].x == 20);
    assert(hold.phase == X70_TOUCH_STOCK_HOLD_FORWARDING);
    send_report(&hold, &log, &second_move, 15, 0, 1, 210);
    send_report(&hold, &log, &up, 15, 0, 1, 220);
    assert(log.count == 4);
    assert(log.events[2].kind == 7 && log.events[2].contacts[0].x == 30);
    assert(log.events[3].kind == 8 && log.events[3].reserved_00 == 0);
}

int main(void)
{
    claimed_touch_stays_out_of_stock();
    unclaimed_reports_replay_in_order_then_flow();
    deadline_releases_reports_and_rest_of_touch();
    return 0;
}
