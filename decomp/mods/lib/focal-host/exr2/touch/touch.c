/* The Focal host's touch input on EXR II (fm_focal_host_touch.h): lib/input's
 * contact records as the toolkit's touch frames. */
#include "target/fm_focal_host_compile.h"
#include "../../include/target/fm_focal_host_provider.h"
#include "../../include/fm_focal_host_touch.h"
#include "focal_gesture.h"
#include "focal_ui.h"
#include "fm_elapsed.h"
#include "fm_event.h"
#include "fm_input.h"
#include "api.h"
#include "target/fm_input_provider.h"
#include "x70_menu.h"
#include "x70_timer_clock.h"

/* The UI task reads; the output callback reads the flags on the same core,
 * between two of the UI task's instructions. */
static struct FM_InputTouchReader *reader;
static FM_FOCAL_SHARED volatile unsigned int capturing, cancel_pending, finger_down;
static FM_FOCAL_SHARED volatile unsigned int touch_arrived;
static struct FM_InputTouch held[2];
static unsigned int held_count, held_next;
/* TOUCH SCREEN SETTING OFF was seen (its gesture cancel was reported). */
static unsigned char touch_off;
/* The newest report with a usable timer time, which dates untimed ones. */
static unsigned int clock_counts, clock_ms;
static unsigned char clock_known;

static unsigned int report_counts(const struct FM_InputTouch *touch)
{
    if (!touch->timestamp_status) {
        clock_counts = touch->timestamp;
        clock_ms = touch->milliseconds;
        clock_known = 1;
        return touch->timestamp;
    }
    return clock_known ?
        clock_counts + FM_Elapsed_since(touch->milliseconds, clock_ms) * X70_TIMER_CLOCK_COUNTS_PER_TICK :
        touch->milliseconds * X70_TIMER_CLOCK_COUNTS_PER_TICK;
}

static int decide_stock_contact(void *context, unsigned int identity, int claimed)
{
    (void)context;
    return FM_Input_touchDecide(identity, claimed);
}

static void discard_touches(void)
{
    struct FM_InputTouch touch;
    unsigned int lost;
    if (!reader) return;
    while (FM_Input_touchRead(reader, &touch, &lost)) {}
}

static int read_report(void *context, struct Focal_TouchReport *out)
{
    (void)context;
    if (cancel_pending) {
        cancel_pending = 0;
        held_count = held_next = 0;
        return -1;
    }
    if (!capturing) return 0;
    /* The provider publishes while stock's own touch UI is on. Drop reports
     * and cancel a gesture in progress once when SET-UP > TOUCH SCREEN
     * SETTING turns it off. */
    if (!FM_Input_touchStockEnabled()) {
        discard_touches();
        held_count = held_next = 0;
        finger_down = 0;
        if (touch_off) return 0;
        touch_off = 1;
        return -1;
    }
    touch_off = 0;
    touch_arrived = 0;
    while (held_next == held_count) {
        struct FM_InputTouch touch;
        unsigned int lost = 0;
        int result = FM_Input_touchRead(reader, &touch, &lost);
        if (lost) {
            held_count = held_next = 0;
            finger_down = 0;
            return -1;
        }
        if (!result) return 0;
        held[0] = touch;
        held_count = 1;
        held_next = 0;
        finger_down = touch.phase == FM_INPUT_TOUCH_DOWN || touch.phase == FM_INPUT_TOUCH_MOVE;
    }
    {
        const struct FM_InputTouch *touch = &held[held_next++];
        /* Stock never sees a touch the page takes, so its timers run on: tell
         * it that the post this step runs in is the photographer's, or AUTO
         * POWER OFF turns the camera off under the finger. */
        x70_menu_post_is_input();
        out->time = report_counts(touch);
        out->time_ms = touch->milliseconds;
        out->x = touch->x;
        out->y = touch->y;
        out->finger = 0;
        out->phase = touch->phase + 1; /* the toolkit's numbering */
        out->timed = !touch->timestamp_status;
        out->stock_contact_held = touch->stock_held != 0;
        out->stock_contact_identity = touch->identity;
        out->stock_contact_decide = out->stock_contact_held ? decide_stock_contact : 0;
        out->stock_contact_context = 0;
        FM_FOCAL_OBSERVE(touch_sample, touch->milliseconds, touch->x, touch->y, touch->phase + 1);
    }
    return 1;
}

static const struct Focal_TouchInput input = {read_report, 0};
static struct Focal_TouchFrame frame = {&input, 0, 0, 0, 0};

void FM_FocalHost_touchOpen(void)
{
    discard_touches();
    held_count = held_next = 0;
    finger_down = 0;
    cancel_pending = 1;
    capturing = 1;
}

void FM_FocalHost_touchClose(void)
{
    capturing = 0;
    finger_down = 0;
    cancel_pending = 1;
}

int FM_FocalHost_touchWantsFrame(void)
{
    return cancel_pending || (capturing && (finger_down || touch_arrived));
}

int FM_FocalHost_touchFrame(unsigned int periods, struct Focal_Event *event)
{
    struct timer_clock_sample clock;
    unsigned int now_ms = FM_FocalHost_timestampMs();
    frame.params = FM_FocalHost__scene.touch;
    if (!FM_FocalHost_touchWantsFrame()) return 0;
    frame.now = x70_timer_clock_read(&clock) ? clock_counts +
        FM_Elapsed_since(now_ms, clock_ms) * X70_TIMER_CLOCK_COUNTS_PER_TICK : clock.timestamp;
    frame.now_ms = now_ms;
    frame.presentation = FM_FocalHost__clockCounts(periods, X70_TIMER_CLOCK_COUNTS_PER_TICK);
    *event = (struct Focal_Event){0};
    event->kind = FOCAL_TOUCHES;
    event->time_ms = now_ms;
    event->touches = &frame;
    return 1;
}

void FM_FocalHost_touchSubmit(unsigned short x, unsigned short y, int down)
{
    struct FM_InputTouch touch = {0};
    struct timer_clock_sample clock;
    touch.x = x;
    touch.y = y;
    touch.phase = down ? FM_INPUT_TOUCH_DOWN : FM_INPUT_TOUCH_UP;
    touch.identity = 1;
    touch.milliseconds = (unsigned int)dispatch_elapsed_milliseconds(0);
    touch.timestamp_status = x70_timer_clock_read(&clock);
    touch.timestamp = clock.timestamp;
    FM_Input_touchPublish(&touch);
}

static void touch_wake(void) { touch_arrived = 1; }

static void initialize_touch_reader(void)
{
    reader = FM_Input_touchOpen();
    (void)FM_Input_touchWake(touch_wake);
}
FM_ON(FM_BootSettings, initialize_touch_reader);

int FM_FocalHostProvider_touchPresent(void) { return 1; }
int FM_FocalHostProvider_touchWake(void (*wake)(void)) { return FM_Input_touchWake(wake); }
/* The panel reports one contact. */
int FM_FocalHost_pinch(struct FM_FocalPinch *out) { (void)out; return 0; }
