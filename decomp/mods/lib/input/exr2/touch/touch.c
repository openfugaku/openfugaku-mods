#include "api.h"
#include "x70mod.h"
#include "platform/osal/osal_dispatch_callback_state.h"
#include "../../include/fm_input.h"
#include "../../include/fm_input_contacts.h"
#include "../../include/target/fm_input_provider.h"
#include "include/x70_touch_stock_hold.h"
#include "x70_timer_clock.h"

/* The stock-contact gate: a balanced reference count from surfaces that take
 * the touch control, and the contact identity stock waits on. */
struct touch_gate {
    volatile unsigned int owners;
    volatile unsigned int active;
    volatile unsigned int identity;
};

static X70_SHARED struct x70_touch_stock_hold stock_hold;
static X70_SHARED struct touch_gate gate;
static struct FM_InputContactState contacts;
static volatile unsigned int latest_stock_contact_held;
enum {
    TOUCH_PANEL_TASK_QUEUE = 0x3a,
    TOUCH_TASK_WAIT_FOREVER = -1,
    TOUCH_TASK_QUEUE_POLL_INTERVAL = 1,
    DISPATCH_RECEIVE_TIMED_OUT = -50,
    TOUCH_STOCK_HOLD_TIMEOUT_MS = 100,
};

static void gate_set_interception(int enabled)
{
    unsigned int count;
    if (enabled) {
        __sync_fetch_and_add(&gate.owners, 1);
        return;
    }
    do count = gate.owners;
    while (count && !__sync_bool_compare_and_swap(&gate.owners, count, count - 1));
}

static int touch_contact_began(const struct TouchEvent *event,
                               unsigned int *identity)
{
    unsigned int reported = (unsigned int)event->contacts[0].contact_code;
    if (!event->reserved_00) {
        *identity = gate.identity;
        return 0;
    }
    if (!gate.active || (reported && gate.identity && reported != gate.identity)) {
        *identity = reported;
        return 1;
    }
    *identity = reported ? reported : gate.identity;
    return 0;
}

static void update_touch_contact_state(const struct TouchEvent *event)
{
    unsigned int reported = (unsigned int)event->contacts[0].contact_code;
    if (!event->reserved_00) {
        gate.active = 0;
        gate.identity = 0;
    } else if (!gate.active || (reported && gate.identity && reported != gate.identity)) {
        gate.active = 1;
        gate.identity = reported;
    } else if (reported && !gate.identity) {
        gate.identity = reported;
    }
}

/* viewport_state.emit_events: SET-UP > TOUCH SCREEN SETTING (setting 0x15d)
 * reaches the panel driver through touch_panel_set_event_emission. */
static int stock_touch_enabled(void)
{
    return *(volatile int *)&viewport_state.emit_events != 0;
}

static void emit_stock_touch(void *context, const struct TouchEvent *event)
{
    (void)context;
    (void)touch_panel_emit_notification(event);
}

static void service_stock_touch_hold(void)
{
    unsigned int now = (unsigned int)dispatch_elapsed_milliseconds(0);
    unsigned int enabled = gate.owners;
    x70_touch_stock_hold_service(&stock_hold, enabled != 0, now,
                                 emit_stock_touch, 0);
}

/* The stock task normally blocks forever on its message queue. While a touch
 * is undecided, wait one positive queue interval at a time so the touch task
 * can honor UI decisions and the deadline even after the final report. */
struct configuration_message;
extern int dispatch_receive_message(unsigned int queue,
                                    struct configuration_message *message,
                                    unsigned int timeout);
static int touch_task_receive(unsigned int queue, void *message, int timeout)
{
    int result;
    if (queue != TOUCH_PANEL_TASK_QUEUE || timeout != TOUCH_TASK_WAIT_FOREVER ||
        !x70_touch_stock_hold_waiting(&stock_hold))
        return dispatch_receive_message(queue, (struct configuration_message *)message,
                                        (unsigned int)timeout);
    while (x70_touch_stock_hold_waiting(&stock_hold)) {
        result = dispatch_receive_message(queue, (struct configuration_message *)message,
                                          TOUCH_TASK_QUEUE_POLL_INTERVAL);
        if (result != DISPATCH_RECEIVE_TIMED_OUT) return result;
        service_stock_touch_hold();
    }
    return dispatch_receive_message(queue, (struct configuration_message *)message,
                                    (unsigned int)timeout);
}

static void publish_touch(const struct TouchEvent *event, int stock_held)
{
    struct FM_InputTouch point, out[2];
    unsigned int identity = (unsigned int)event->contacts[0].contact_code;
    unsigned int count, i;
    struct timer_clock_sample clock;
    point.milliseconds = (unsigned int)dispatch_elapsed_milliseconds(0);
    point.timestamp_status = x70_timer_clock_read(&clock);
    point.timestamp = clock.timestamp;
    point.x = event->contacts[0].x;
    point.y = event->contacts[0].y;
    point.identity = identity;
    point.phase = FM_INPUT_TOUCH_DOWN;
    point.stock_held = stock_held != 0;
    count = FM_Input_contactReport(&contacts, event->reserved_00, event->kind,
                                   identity, &point, out);
    for (i = 0; i < count; ++i) FM_Input_touchPublish(&out[i]);
}

static int touch_notification(const struct TouchEvent *event)
{
    unsigned int identity, now;
    int began = touch_contact_began(event, &identity);
    latest_stock_contact_held = 0;
    now = (unsigned int)dispatch_elapsed_milliseconds(0);
    latest_stock_contact_held = (unsigned int)x70_touch_stock_hold_report(
            &stock_hold, event, identity, began, gate.owners != 0, now,
            TOUCH_STOCK_HOLD_TIMEOUT_MS, emit_stock_touch, 0);
    if (latest_stock_contact_held) return 0;
    return touch_panel_emit_notification(event);
}

static void touch_report_decoded(int saved_context)
{
    /* Stock's emit_events gates UI notifications, not controller sampling.
     * Publish every decoded report before leaving the task's critical section. */
    update_touch_contact_state(&latest_touch_event);
    if (!stock_touch_enabled()) latest_stock_contact_held = 0;
    publish_touch(&latest_touch_event, latest_stock_contact_held);
    latest_stock_contact_held = 0;
    dispatch_leave_nested_critical(saved_context);
}
/* Every 500 ms stock checks that the panel's heartbeat register moves across
 * four display refreshes, and holds the panel semaphore through that wait, so
 * the panel task reads no report for about 100 ms: a swipe lifted then looks
 * like a finger that had stopped, and does nothing. The wait touches no panel
 * register, so give the semaphore back for its length. Entered and left with
 * the semaphore held, as the check expects. */
static int touch_check_wait_refreshes(unsigned int cycles)
{
    const unsigned int semaphore = (unsigned int)viewport_state.semaphore;
    int waited, taken;
    (void)dispatch_signal_reserved_wait(semaphore);
    waited = touch_panel_wait_refreshes(cycles);
    taken = dispatch_wait_reserved_timed(semaphore, -1);
    return waited ? waited : taken;
}
/* Stock 0095e34c = ebfffced, BL 0095d708. */
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&touch_panel_check_start_progress + 0x64, &touch_check_wait_refreshes, 0xebfffced, "touch_panel_check_start_progress+0x64");
/* Stock 0095e060 = ebfffcbc, BL 0095d358; only the task's call is tapped.
 * Ordinary AAPCS C wrapper preserves the caller's callee-saved registers. */
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&touch_panel_task + 0x3d0, &touch_notification, 0xebfffcbc, "touch_panel_task+0x3d0");
/* Stock 0095ddcc = eb01949b, BL 009c3040. Poll only while one contact is held. */
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&touch_panel_task + 0x13c, &touch_task_receive, 0xeb01949b, "touch_panel_task+0x13c");
/* Stock 0095e06c = eb018cd9, BL 009c13d8. The emit_events == 0
 * branch joins at 0095e068, so this call runs for every decoded report. */
X70MOD_RECORD(X70MOD_KIND_BL, (unsigned int)&touch_panel_task + 0x3dc, &touch_report_decoded, 0xeb018cd9, "touch_panel_task+0x3dc");

int FM_InputExr2Touch_take(unsigned int control)
{
    (void)control;
    gate_set_interception(1);
    return 1;
}

void FM_InputExr2Touch_give(unsigned int control)
{
    (void)control;
    gate_set_interception(0);
}

int FM_InputExr2Touch_decide(unsigned int identity, int claimed)
{
    return x70_touch_stock_hold_decide(&stock_hold, identity, claimed);
}

int FM_InputExr2Touch_present(void) { return 1; }

int FM_InputExr2Touch_stockEnabled(void) { return stock_touch_enabled(); }
