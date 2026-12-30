/* A moving frame gets its next output boundary from the display, and from the
 * pacer when the display brings none: an X-T20 option list otherwise stays at
 * the first frame of its scroll. */
#include "target/fm_focal_host_frame_pacer.h"
#include "target/fm_focal_host_provider.h"
#include "fm_focal_host_frame.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "utest.h"

static struct x70_timer *pending;
static unsigned int motion_frames, motion_wait, boundaries;
static int shown = 1;
volatile unsigned int FM_FocalHost__boundaries;

int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void))
{
    if (id != X70_TIMER_ONESHOT || pending) return -1;
    timer->callback = callback;
    timer->ms = ms;
    pending = timer;
    return 0;
}

int x70_timer_stop(struct x70_timer *timer)
{
    if (pending == timer) pending = 0;
    return 0;
}

int x70_menu_post(void (*callback)(void)) { callback(); return 0; }
static int is_shown(void) { return shown; }
static const struct FM_FocalHostPacer body = {33u, is_shown};

int FM_FocalHost__motion(unsigned int *wait_ms)
{
    *wait_ms = motion_wait;
    return motion_frames != 0;
}

/* Each boundary moves one frame on. A moving layer needs no frame step, so
 * nothing but the pacer arms again. */
void FM_FocalEngine_outputBoundary(void)
{
    ++boundaries;
    ++FM_FocalHost__boundaries;
    if (motion_frames) --motion_frames;
}

/* The pending timer fires; its delay, or 0 with none armed. */
static unsigned int fire(void)
{
    struct x70_timer *timer = pending;
    unsigned int ms;
    if (!timer) return 0;
    pending = 0;
    ms = timer->ms;             /* the callback may arm it again */
    timer->callback();
    return ms;
}

static void reset(unsigned int frames)
{
    pending = 0;
    motion_frames = frames;
    motion_wait = boundaries = 0;
    shown = 1;
}

UTEST(frame_pacer, a_scroll_whose_boundaries_are_lost_runs_to_its_end)
{
    unsigned int fired = 0;
    reset(5);
    FM_FocalHostPacer_step(&body);
    while (pending && fired < 20u) {
        EXPECT_EQ(fire(), 33u);
        ++fired;
    }
    EXPECT_EQ(motion_frames, 0u);
    EXPECT_EQ(boundaries, 5u);
    EXPECT_TRUE(pending == 0);
}

UTEST(frame_pacer, output_passes_that_come_leave_it_nothing_to_do)
{
    unsigned int frame;
    reset(5);
    FM_FocalHostPacer_step(&body);
    for (frame = 0; frame < 5u; ++frame) {
        FM_FocalEngine_outputBoundary();
        FM_FocalHostPacer_pass(&body);
    }
    (void)fire();
    EXPECT_EQ(boundaries, 5u);
    EXPECT_TRUE(pending == 0);
}

/* The X-Processor Pro renderer reports its boundaries without an output pass. */
UTEST(frame_pacer, a_boundary_from_the_renderer_holds_the_pacer_back)
{
    unsigned int frame;
    reset(6);
    FM_FocalHostPacer_step(&body);
    for (frame = 0; frame < 5u; ++frame) {
        FM_FocalEngine_outputBoundary();
        EXPECT_EQ(fire(), 33u);
    }
    EXPECT_EQ(boundaries, 5u);
    EXPECT_EQ(fire(), 33u);     /* and none came: the pacer steps in */
    EXPECT_EQ(boundaries, 6u);
}

UTEST(frame_pacer, an_idle_page_arms_nothing_again)
{
    reset(0);
    FM_FocalHostPacer_step(&body);
    (void)fire();
    EXPECT_EQ(boundaries, 0u);
    EXPECT_TRUE(pending == 0);
}

UTEST(frame_pacer, a_motion_that_waits_gets_its_boundary_at_its_time)
{
    reset(1);
    motion_wait = 400;
    FM_FocalHostPacer_step(&body);
    (void)fire();
    EXPECT_EQ(boundaries, 0u);
    motion_wait = 0;
    EXPECT_EQ(fire(), 400u);
    EXPECT_EQ(boundaries, 1u);
}

UTEST(frame_pacer, a_hidden_page_is_not_paced)
{
    reset(3);
    FM_FocalHostPacer_step(&body);
    FM_FocalHostPacer_stop();
    EXPECT_EQ(fire(), 0u);
    FM_FocalHostPacer_step(&body);
    shown = 0;
    (void)fire();
    FM_FocalHostPacer_step(&body);
    EXPECT_EQ(boundaries, 0u);
    EXPECT_TRUE(pending == 0);
}

UTEST_MAIN();
