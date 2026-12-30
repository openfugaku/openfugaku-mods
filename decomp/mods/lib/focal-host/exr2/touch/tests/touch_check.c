/* Stock never sees a touch the app takes, so each report the app reads must
 * be passed on as activity: without it AUTO POWER OFF turns the camera off
 * while a finger moves the menu (X70 1.10). A frame without a report must
 * not be, or an open menu would keep the camera on. */
#include "fm_focal_host.h"
#include "fm_focal_host_touch.h"
#include "target/fm_focal_host_provider.h"
#include "focal_gesture.h"
#include "focal_ui.h"
#include "fm_input.h"
#include "x70_timer_clock.h"
#include "utest.h"

void FM_BootSettings_deliver(void);

static struct FM_InputTouch reports[8];
static unsigned int report_count, report_next, taken;
static int stock_enabled = 1;
static void (*wake_app)(void);

void x70_menu_post_is_input(void) { ++taken; }
int dispatch_elapsed_milliseconds(int start_ticks) { (void)start_ticks; return 0; }
unsigned int FM_FocalHost_timestampMs(void) { return 0; }
int x70_timer_clock_read(struct timer_clock_sample *out) { (void)out; return -1; }
int FM_Input_touchDecide(unsigned int identity, int claimed) { (void)identity; (void)claimed; return 1; }
int FM_Input_touchStockEnabled(void) { return stock_enabled; }
int FM_Input_touchWake(void (*wake)(void)) { wake_app = wake; return 0; }

void FM_Input_touchPublish(const struct FM_InputTouch *touch)
{
    reports[report_count++] = *touch;
    wake_app();
}

struct FM_InputTouchReader *FM_Input_touchOpen(void)
{
    static struct FM_InputTouchReader reader;
    return &reader;
}

int FM_Input_touchRead(struct FM_InputTouchReader *reader, struct FM_InputTouch *out, unsigned int *lost)
{
    (void)reader;
    *lost = 0;
    if (report_next == report_count) return 0;
    *out = reports[report_next++];
    return 1;
}

static const struct Focal_GestureParams params;
struct FM_FocalHostScene FM_FocalHost__scene = {.touch = &params, .attached = 1};
unsigned int FM_FocalHost__clockCounts(unsigned int periods, float per_ms) { (void)periods; (void)per_ms; return 0; }

/* One frame step: every report the toolkit would read. */
static unsigned int frame(void)
{
    struct Focal_Event event;
    struct Focal_TouchReport report;
    unsigned int read = 0;
    int result;
    if (!FM_FocalHost_touchFrame(0, &event)) return 0;
    while ((result = event.touches->input->read(event.touches->input->context, &report)))
        if (result > 0) ++read;
    return read;
}

static void open_touch(void)
{
    if (!wake_app) FM_BootSettings_deliver();
    report_count = report_next = 0;
    stock_enabled = 1;
    FM_FocalHost_touchOpen();
    (void)frame(); /* the open's own cancellation */
    taken = 0;
}

UTEST(runtime_touch, each_report_the_app_takes_is_activity)
{
    open_touch();
    FM_FocalHost_touchSubmit(360, 380, 1);
    FM_FocalHost_touchSubmit(360, 340, 1);
    FM_FocalHost_touchSubmit(360, 260, 0);
    EXPECT_EQ(frame(), 3u);
    EXPECT_EQ(taken, 3u);
}

UTEST(runtime_touch, a_frame_without_a_report_is_not_activity)
{
    open_touch();
    (void)frame();
    EXPECT_EQ(taken, 0u);
}

UTEST(runtime_touch, a_closed_app_or_disabled_touch_screen_takes_nothing)
{
    open_touch();
    stock_enabled = 0;
    FM_FocalHost_touchSubmit(360, 380, 1);
    (void)frame();
    EXPECT_EQ(taken, 0u);
    FM_FocalHost_touchClose();
    stock_enabled = 1;
    FM_FocalHost_touchSubmit(360, 380, 1);
    (void)frame();
    EXPECT_EQ(taken, 0u);
}

UTEST_MAIN();
