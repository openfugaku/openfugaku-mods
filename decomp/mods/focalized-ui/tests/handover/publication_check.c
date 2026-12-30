/* An open menu takes the display back after stock changed outputs. The
 * display drops what was drawn while it was hidden, so the show itself must
 * ask for the frame. */
#include "session_internal.h"
#include "session_platform.h"
#include "utest.h"

enum Focalized_SessionState Focalized_sessionPhase;
static int hidden, show_result, frame_wanted, scheduled, failure;

enum Focalized_AppStatus Focalized_sessionAppStatus(void) { return FOCALIZED_APP_OPEN; }
int Focalized_sessionStockFollowRoot(int start) { (void)start; return 0; }
int Focalized_sessionStockLeft(void) { return 0; }
void Focalized_sessionStockHoldSelection(void) {}
void Focalized_sessionGo(enum Focalized_HandoverCause cause) { (void)cause; }
int Focalized_sessionAppOpen(void) { return 1; }
void FM_FocalHost_wait(unsigned int ticks) { (void)ticks; }
void FM_FocalHost_schedule(void) { ++scheduled; }
void FM_FocalHost_changed(void) {}
void FM_FocalHost_fail(int error) { failure = error; }
int FM_FocalHost_failed(void) { return failure != 0; }
void FM_FocalHost_redraw(void) { frame_wanted = 1; }
int FM_FocalHost_displayHidden(void) { return hidden; }
enum FM_FocalDisplayState FM_FocalHost_displayState(void) { return FM_FOCAL_DISPLAY_RUNNING; }
int FM_FocalHost_show(void)
{
    if (!show_result) hidden = 0;
    return show_result;
}

static void output_changed(void)
{
    Focalized_sessionPhase = FOCALIZED_SESSION_OPEN;
    hidden = 1;
    show_result = frame_wanted = scheduled = failure = 0;
}

UTEST(publication, a_menu_shown_again_draws_a_frame_for_the_new_output)
{
    output_changed();
    EXPECT_EQ(FM_FOCAL_LAYOUT, Focalized_sessionPrepareFrame());
    EXPECT_FALSE(hidden);
    EXPECT_TRUE(frame_wanted);
}

UTEST(publication, a_menu_already_shown_asks_for_nothing)
{
    output_changed();
    hidden = 0;
    EXPECT_EQ(FM_FOCAL_LAYOUT, Focalized_sessionPrepareFrame());
    EXPECT_FALSE(frame_wanted);
    EXPECT_EQ(0, scheduled);
}

UTEST(publication, a_display_not_ready_is_asked_again)
{
    output_changed();
    show_result = 1;
    EXPECT_EQ(FM_FOCAL_LAYOUT, Focalized_sessionPrepareFrame());
    EXPECT_TRUE(hidden);
    EXPECT_FALSE(frame_wanted);
    EXPECT_EQ(1, scheduled);
}

UTEST_MAIN();
