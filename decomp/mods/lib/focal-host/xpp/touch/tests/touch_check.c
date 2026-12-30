/* Stock never sees a touch the page takes on the XPP-family bodies, so each
 * report the page reads must be passed on as activity: without it AUTO POWER
 * OFF turns the camera off while a finger moves the menu (X-T3 5.11). A frame
 * without a report must not be, or an open menu would keep the camera on. */
#include "fm_focal_host.h"
#include "fm_focal_host_touch.h"
#include "target/fm_focal_host_compile.h"
#include "target/fm_focal_host_panel.h"
#include "target/fm_focal_host_provider.h"
#include "focal_gesture.h"
#include "focal_ui.h"
#include "utest.h"

static unsigned int taken;
static int panel_mode = 1;

void FM_FocalHostPanel_touchTaken(void) { ++taken; }
int FM_FocalHostPanel_mode(void) { return panel_mode; }
void FM_FocalHostPanel_opened(void) {}
void FM_FocalHostPanel_closed(void) {}
void FM_FocalHostPanel_toScreen(unsigned short *x, unsigned short *y) { (void)x; (void)y; }
unsigned int FM_FocalHost_timestampMs(void) { return 0; }
void FM_FocalHost_schedule(void) {}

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
    panel_mode = 1;
    FM_FocalHost_touchOpen();
    (void)frame(); /* the open's own cancellation */
    taken = 0;
}

UTEST(xpp_touch, each_report_the_page_takes_is_activity)
{
    open_touch();
    FM_FocalHost_touchSubmit(360, 380, 1);
    FM_FocalHost_touchSubmit(360, 340, 1);
    FM_FocalHost_touchSubmit(360, 260, 0);
    EXPECT_EQ(frame(), 3u);
    EXPECT_EQ(taken, 3u);
}

UTEST(xpp_touch, a_frame_without_a_report_is_not_activity)
{
    open_touch();
    (void)frame();
    FM_FocalHost_touchSubmit(360, 380, 1);
    (void)frame();
    taken = 0;
    EXPECT_TRUE(FM_FocalHost_touchWantsFrame()); /* a resting finger keeps frames coming */
    EXPECT_EQ(frame(), 0u);
    EXPECT_EQ(taken, 0u);
}

UTEST(xpp_touch, a_closed_page_or_another_mode_takes_nothing)
{
    open_touch();
    panel_mode = 0;
    FM_FocalHost_touchSubmit(360, 380, 1);
    (void)frame();
    panel_mode = 1;
    FM_FocalHost_touchClose();
    FM_FocalHost_touchSubmit(360, 380, 1);
    (void)frame();
    EXPECT_EQ(taken, 0u);
}

UTEST_MAIN();
