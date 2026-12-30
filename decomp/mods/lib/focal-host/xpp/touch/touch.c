/* The Focal host's touch input on the XPP-family bodies (X-Processor 4 and X-Processor Pro). The
 * stock touch task decodes each panel report into two 12-byte contact slots (state at +0 and +12:
 * 1 begin, 2 moved, 3 end, 0 idle; identity at +4; x at +8 and y at +10, panel pixels) and hands the
 * record to stock's gesture recognizer. This hooks that hand-off: the record is queued for the UI
 * task, and a platform can keep stock from seeing the touches the page takes. */
#include "target/fm_focal_host_compile.h"
#include "../../include/target/fm_focal_host_panel.h"
#include "../../include/target/fm_focal_host_provider.h"
#include "../../include/fm_focal_host_touch.h"
#include "focal_gesture.h"
#include "focal_ui.h"
#include "fm_hook.h"
#include "api.h"

enum {
    XPP_TOUCH_REPORT_BYTES = 24u,
    XPP_TOUCH_QUEUE_CAPACITY = 32u,
    XPP_TOUCH_WAIT_FOR_LIFT = 1u,
    XPP_TOUCH_WAIT_FOR_NEW = 2u,
};

struct xpp_touch_item {
    unsigned char report[XPP_TOUCH_REPORT_BYTES];
    unsigned int milliseconds;
};

static struct xpp_touch_item xpp_touch_queue[XPP_TOUCH_QUEUE_CAPACITY];
static volatile unsigned int xpp_touch_read, xpp_touch_write;
static volatile unsigned int xpp_touch_lost, xpp_touch_capturing;
static volatile unsigned int xpp_touch_cancel_pending, xpp_touch_finger_down;
static struct Focal_TouchReport xpp_touch_held[2], xpp_touch_last;
static unsigned int xpp_touch_held_count, xpp_touch_held_next;
static unsigned int xpp_touch_tracking, xpp_touch_identity, xpp_touch_suppress;
static struct Focal_TouchFrame xpp_touch_frame;
static struct FM_FocalPinch xpp_touch_pinch;
/* The host's touch wake (FM_FocalHostProvider_touchWake): a report on a
 * still page has no output boundary to carry it to the UI task. */
static void (*volatile xpp_touch_wake)(void);

static unsigned short xpp_touch_u16(const unsigned char *bytes)
{
    return (unsigned short)((unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8));
}

static unsigned int xpp_touch_u32(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8) |
        ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24);
}

static float xpp_touch_clock_per_ms(void)
{
    float value = xpp_touch_frame.params ? xpp_touch_frame.params->clock_per_ms : 0.0f;
    return value > 0.0f ? value : 1.0f;
}

/* The touch clock wraps modulo 2^32, as the recognizers' differences
 * expect; a float-to-unsigned conversion past UINT_MAX would saturate. */
static unsigned int xpp_touch_clock(unsigned int milliseconds, float clock_per_ms)
{
    return (unsigned int)(unsigned long long)((double)milliseconds * clock_per_ms);
}

static void xpp_touch_set_report(struct Focal_TouchReport *out,
                                 unsigned int milliseconds, unsigned short x,
                                 unsigned short y, unsigned int phase)
{
    out->time = xpp_touch_clock(milliseconds, xpp_touch_clock_per_ms());
    out->time_ms = milliseconds;
    out->x = x;
    out->y = y;
    out->finger = 0;
    out->phase = (unsigned char)phase;
    out->timed = 1;
}

static void xpp_touch_reset_tracking(void)
{
    xpp_touch_held_count = xpp_touch_held_next = 0;
    xpp_touch_last = (struct Focal_TouchReport){0};
    xpp_touch_tracking = xpp_touch_identity = xpp_touch_suppress = 0;
    xpp_touch_finger_down = 0;
    xpp_touch_pinch = (struct FM_FocalPinch){0};
}

int FM_FocalHost_pinch(struct FM_FocalPinch *out)
{
    if (!out) return 0;
    *out = xpp_touch_pinch;
    if (xpp_touch_pinch.phase == 3u) xpp_touch_pinch.phase = 0u;
    return out->active || out->phase == 3u;
}

static unsigned int xpp_touch_decode(const struct xpp_touch_item *item,
                                     struct Focal_TouchReport out[2])
{
    const unsigned char *first = item->report;
    const unsigned char *second = item->report + 12u;
    /* Stock publishes 1=begin, 2=continued/moved, 3=end, 0=idle. */
    unsigned int active_first = first[0] == 1u || first[0] == 2u;
    unsigned int active_second = second[0] == 1u || second[0] == 2u;
    unsigned int contacts = active_first + active_second;
    const unsigned char *point;
    unsigned int identity;
    unsigned short x, y;

    if (!contacts) {
        if (xpp_touch_pinch.active) {
            xpp_touch_pinch.active = 0u;
            xpp_touch_pinch.phase = 3u;
            ++xpp_touch_pinch.seq;
        }
        if (!xpp_touch_tracking) {
            xpp_touch_suppress = 0;
            return 0;
        }
        out[0] = xpp_touch_last;
        xpp_touch_set_report(&out[0], item->milliseconds, xpp_touch_last.x,
                              xpp_touch_last.y, FOCAL_TOUCH_ENDED);
        xpp_touch_tracking = xpp_touch_finger_down = 0;
        xpp_touch_suppress = 0;
        return 1;
    }

    if (contacts > 1u) {
        unsigned short x0 = xpp_touch_u16(first + 8u), y0 = xpp_touch_u16(first + 10u);
        unsigned short x1 = xpp_touch_u16(second + 8u), y1 = xpp_touch_u16(second + 10u);
        FM_FocalHostPanel_toScreen(&x0, &y0);
        FM_FocalHostPanel_toScreen(&x1, &y1);
        xpp_touch_pinch.phase = xpp_touch_pinch.active ? 2u : 1u;
        xpp_touch_pinch.active = 1u;
        xpp_touch_pinch.x0 = x0;
        xpp_touch_pinch.y0 = y0;
        xpp_touch_pinch.x1 = x1;
        xpp_touch_pinch.y1 = y1;
        ++xpp_touch_pinch.seq;
        if (xpp_touch_tracking) {
            out[0] = xpp_touch_last;
            xpp_touch_set_report(&out[0], item->milliseconds, xpp_touch_last.x,
                                  xpp_touch_last.y, FOCAL_TOUCH_CANCELED);
            xpp_touch_tracking = 0;
            xpp_touch_finger_down = 0;
            xpp_touch_suppress = XPP_TOUCH_WAIT_FOR_LIFT;
            return 1;
        }
        xpp_touch_suppress = XPP_TOUCH_WAIT_FOR_LIFT;
        return 0;
    }

    if (xpp_touch_pinch.active) {
        xpp_touch_pinch.active = 0u;
        xpp_touch_pinch.phase = 3u;
        ++xpp_touch_pinch.seq;
    }

    point = active_first ? first : second;
    identity = xpp_touch_u32(point + 4u);
    if (xpp_touch_suppress == XPP_TOUCH_WAIT_FOR_LIFT) return 0;
    if (xpp_touch_suppress == XPP_TOUCH_WAIT_FOR_NEW && identity == xpp_touch_identity)
        return 0;
    xpp_touch_suppress = 0;
    x = xpp_touch_u16(point + 8u);
    y = xpp_touch_u16(point + 10u);
    FM_FocalHostPanel_toScreen(&x, &y);

    if (xpp_touch_tracking && identity != xpp_touch_identity) {
        out[0] = xpp_touch_last;
        xpp_touch_set_report(&out[0], item->milliseconds, xpp_touch_last.x,
                              xpp_touch_last.y, FOCAL_TOUCH_CANCELED);
        xpp_touch_set_report(&out[1], item->milliseconds, x, y, FOCAL_TOUCH_BEGAN);
        xpp_touch_last = out[1];
        xpp_touch_identity = identity;
        xpp_touch_tracking = xpp_touch_finger_down = 1;
        return 2;
    }

    xpp_touch_set_report(&out[0], item->milliseconds, x, y,
                          xpp_touch_tracking ? FOCAL_TOUCH_MOVED : FOCAL_TOUCH_BEGAN);
    xpp_touch_last = out[0];
    xpp_touch_identity = identity;
    xpp_touch_tracking = xpp_touch_finger_down = 1;
    return 1;
}

static void xpp_touch_enqueue(const unsigned char *report)
{
    unsigned int write, read, i;
    struct xpp_touch_item *item;
    if (!report || !FM_FocalHostPanel_mode() || !xpp_touch_capturing) return;
    write = xpp_touch_write;
    read = xpp_touch_read;
    if (write - read >= XPP_TOUCH_QUEUE_CAPACITY) {
        xpp_touch_lost = 1;
        if (xpp_touch_wake) xpp_touch_wake();
        else FM_FocalHost_schedule();
        return;
    }
    item = &xpp_touch_queue[write % XPP_TOUCH_QUEUE_CAPACITY];
    for (i = 0; i < XPP_TOUCH_REPORT_BYTES; ++i) item->report[i] = report[i];
    item->milliseconds = FM_FocalHost_timestampMs();
    __sync_synchronize();
    xpp_touch_write = write + 1u;
    if (xpp_touch_wake) xpp_touch_wake();
    else FM_FocalHost_schedule();
}

static int xpp_touch_read_report(void *context, struct Focal_TouchReport *out)
{
    (void)context;
    if (xpp_touch_cancel_pending) {
        xpp_touch_cancel_pending = 0;
        xpp_touch_reset_tracking();
        return -1;
    }
    if (!FM_FocalHostPanel_mode() || !xpp_touch_capturing) return 0;
    if (xpp_touch_lost) {
        unsigned int identity = xpp_touch_identity;
        xpp_touch_lost = 0;
        xpp_touch_read = xpp_touch_write;
        xpp_touch_reset_tracking();
        xpp_touch_identity = identity;
        xpp_touch_suppress = XPP_TOUCH_WAIT_FOR_NEW;
        return -1;
    }
    while (xpp_touch_held_next == xpp_touch_held_count) {
        unsigned int read = xpp_touch_read;
        unsigned int write = xpp_touch_write;
        struct xpp_touch_item item;
        if (read == write) return 0;
        __sync_synchronize();
        item = xpp_touch_queue[read % XPP_TOUCH_QUEUE_CAPACITY];
        __sync_synchronize();
        xpp_touch_read = read + 1u;
        xpp_touch_held_next = 0;
        xpp_touch_held_count = xpp_touch_decode(&item, xpp_touch_held);
    }
    *out = xpp_touch_held[xpp_touch_held_next++];
    /* Stock never sees a touch the page takes, so its timers run on: report it,
     * or AUTO POWER OFF turns the camera off under the finger. */
    FM_FocalHostPanel_touchTaken();
    FM_FOCAL_OBSERVE(touch_sample, (unsigned int)out->time_ms, (unsigned int)out->x,
                   (unsigned int)out->y, out->phase);
    return 1;
}

static const struct Focal_TouchInput xpp_touch_source = {xpp_touch_read_report, 0};

int FM_FocalHostProvider_touchPresent(void) { return 1; }

int FM_FocalHostProvider_touchWake(void (*wake)(void))
{
    xpp_touch_wake = wake;
    return 0;
}

/* An owner holds capture from FM_FocalHost_touchOpen until FM_FocalHost_touchClose. The
 * open may come while the mode does not let the panel be read (the page
 * opens before the body's mode settles, or a set-up screen is up): then the
 * request stands and capture starts at the first moment the mode allows, from
 * either side of the hand-off (the panel task's report or the UI task's
 * frame). Asking once and dropping the request left a whole visit without
 * touch (the first playback open after start-up on the camera: touch_opens 1,
 * every swipe went to stock's recognizer, no page slide). */
/* Atomic open/capture state machine shared between the UI task and stock's
 * touch panel task so a concurrent FM_FocalHost_touchClose() can never be overwritten
 * by an in-flight xpp_touch_start(). */
enum {
    XPP_TOUCH_IDLE = 0u,
    XPP_TOUCH_REQUESTED = 1u,
    XPP_TOUCH_STARTING = 2u,
    XPP_TOUCH_CAPTURING = 3u,
    XPP_TOUCH_CLOSING = 4u,
};
static volatile unsigned int xpp_touch_state;

static void xpp_touch_start(void)
{
    unsigned int write;
    unsigned int expected = XPP_TOUCH_STARTING;
    xpp_touch_capturing = 0;
    write = xpp_touch_write;
    xpp_touch_read = write;
    xpp_touch_lost = 0;
    xpp_touch_reset_tracking();
    xpp_touch_held_count = xpp_touch_held_next = 0;
    xpp_touch_cancel_pending = 1;
    __sync_synchronize();
    if (!__atomic_compare_exchange_n(&xpp_touch_state, &expected, XPP_TOUCH_CAPTURING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        /* FM_FocalHost_touchClose() arrived while starting: tear down cleanly. */
        xpp_touch_capturing = 0;
        __atomic_store_n(&xpp_touch_state, XPP_TOUCH_IDLE, __ATOMIC_RELEASE);
        return;
    }
    xpp_touch_capturing = 1;
    FM_FocalHostPanel_opened();
}

/* A request the mode gate declined starts as soon as the mode allows. Called
 * from task context only: the panel task's report and the UI task's touch
 * frame. FM_FocalHost_touchWantsFrame also runs in the output interrupt, so it only
 * asks for that frame and writes nothing. */
static void xpp_touch_retry_open(void)
{
    unsigned int expected = XPP_TOUCH_REQUESTED;
    if (__atomic_load_n(&xpp_touch_state, __ATOMIC_ACQUIRE) != XPP_TOUCH_REQUESTED) return;
    if (!FM_FocalHostPanel_mode()) return;
    if (!__atomic_compare_exchange_n(&xpp_touch_state, &expected, XPP_TOUCH_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return;
    xpp_touch_start();
}

void FM_FocalHost_touchOpen(void)
{
    unsigned int state = __atomic_load_n(&xpp_touch_state, __ATOMIC_ACQUIRE);
    while (state == XPP_TOUCH_IDLE || state == XPP_TOUCH_CLOSING) {
        if (__atomic_compare_exchange_n(&xpp_touch_state, &state, XPP_TOUCH_REQUESTED,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            break;
    }
    xpp_touch_retry_open();
}

void FM_FocalHost_touchClose(void)
{
    /* The close always ends capture: a mode that stopped allowing the panel
     * (a set-up screen over the page) must not leave stock's recognizer
     * withheld after the owner is gone. */
    unsigned int state = __atomic_load_n(&xpp_touch_state, __ATOMIC_ACQUIRE);
    for (;;) {
        const unsigned int next = state == XPP_TOUCH_STARTING ? XPP_TOUCH_CLOSING : XPP_TOUCH_IDLE;
        if (__atomic_compare_exchange_n(&xpp_touch_state, &state, next,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            break;
    }
    xpp_touch_capturing = 0;
    xpp_touch_read = xpp_touch_write;
    xpp_touch_lost = 0;
    xpp_touch_reset_tracking();
    xpp_touch_cancel_pending = 1;
    FM_FocalHostPanel_closed();
}

int FM_FocalHost_touchWantsFrame(void)
{
    if (!FM_FocalHostPanel_mode()) return 0;
    return (__atomic_load_n(&xpp_touch_state, __ATOMIC_ACQUIRE) == XPP_TOUCH_REQUESTED) ||
        xpp_touch_cancel_pending ||
        (xpp_touch_capturing && (xpp_touch_finger_down || xpp_touch_lost ||
                                  xpp_touch_read != xpp_touch_write));
}

int FM_FocalHost_touchFrame(unsigned int periods, struct Focal_Event *event)
{
    unsigned int now_ms;
    float clock_per_ms;
    xpp_touch_retry_open();
    if (!FM_FocalHostPanel_mode() || !event || !FM_FocalHost_touchWantsFrame() ||
        !FM_FocalHost__scene.attached) return 0;
    now_ms = FM_FocalHost_timestampMs();
    xpp_touch_frame.input = &xpp_touch_source;
    xpp_touch_frame.params = FM_FocalHost__scene.touch;
    clock_per_ms = xpp_touch_clock_per_ms();
    xpp_touch_frame.now = xpp_touch_clock(now_ms, clock_per_ms);
    xpp_touch_frame.now_ms = now_ms;
    xpp_touch_frame.presentation = FM_FocalHost__clockCounts(periods, clock_per_ms);
    *event = (struct Focal_Event){0};
    event->kind = FOCAL_TOUCHES;
    event->time_ms = now_ms;
    event->touches = &xpp_touch_frame;
    return 1;
}

void FM_FocalHost_touchSubmit(unsigned short x, unsigned short y, int down)
{
    unsigned char report[XPP_TOUCH_REPORT_BYTES] = {0};
    xpp_touch_retry_open();
    if (!FM_FocalHostPanel_mode() || !xpp_touch_capturing) return;
    if (down) {
        report[0] = 1u;
        report[8] = (unsigned char)x;
        report[9] = (unsigned char)(x >> 8);
        report[10] = (unsigned char)y;
        report[11] = (unsigned char)(y >> 8);
    }
    xpp_touch_enqueue(report);
}

/* A touch sequence the page took, from its first contact to the lift, never reaches stock's
 * gesture recognizer (touch AF, touch shutter, stock menu rows). One that began before the page
 * took input goes on to stock whole. */
static unsigned int xpp_touch_taking;

int touch_panel_dispatch_record_hook(unsigned int *args)
{
    const unsigned char *report = (const unsigned char *)(unsigned long)args[0];
    unsigned int active = report[0] == 1u || report[0] == 2u ||
        report[12] == 1u || report[12] == 2u;
    unsigned int taken;
    /* The report is the first thing that sees the allowed mode again: the
     * gesture that arrives then is the page's, so start capture before this
     * record is queued and judged. */
    xpp_touch_retry_open();
    xpp_touch_enqueue(report);
    if (active && xpp_touch_capturing) xpp_touch_taking = 1;
    taken = xpp_touch_taking;
    if (!active) xpp_touch_taking = 0;
    return (int)taken;
}

FM_HOOK_ENTRY_ARGS(touch_panel_dispatch_record, touch_panel_dispatch_record_hook);
