/* The display's task over the UI and USB tasks, one processor, in steps of
 * 0.1 ms: the production schedule and Focal's production image rule, with a
 * view that asks for frames or has images to prepare. The highest ready task
 * runs; the display's task is above the UI task, and the UI task above USB.
 * The UI task takes its posts and key presses in order. Timers run out at the
 * kernel's interrupt, every 10 ms. */
#include "fm_frame_schedule.h"
#include "image_progress.h"
#include "utest.h"
#include <string.h>

#define PERIOD 180u     /* 18 ms */
#define INTERRUPT 100u  /* 10 ms */
#define SECOND 10000u

static struct sim {
    struct FM_FrameSchedule schedule;
    struct Focal_ImageProgress images;
    /* The view. */
    int shown, always_asks, always_defers, draws_pixels, continuous, unpaced, input;
    unsigned int missing, stuck, per_frame, cost;
    /* The camera. */
    unsigned int now, queued, left, flip;
    enum { UI_NONE, UI_POLL, UI_DRAW, UI_KEY } ui[4]; /* the UI task's queue */
    unsigned int ui_count, timer, timer_ms;
    unsigned int key_every, key_at, keys, longest_key_wait;
    unsigned int frames, usb_time, usb_gap, longest_usb_gap, work_done_at;
} s;

static int waits_for_ui(int what)
{
    for (unsigned int i = 0; i < s.ui_count; ++i) if ((int)s.ui[i] == what) return 1;
    return 0;
}

static void post_ui(int what)
{
    if (!waits_for_ui(what)) s.ui[s.ui_count++] = what;
}

static void next(enum FM_FrameNext action)
{
    if (action == FM_FRAME_POST) s.queued = 1;
    /* display.c: one at a time, from the ask to the draw. */
    if (action == FM_FRAME_ASK_UI && !s.timer && !waits_for_ui(UI_DRAW)) post_ui(UI_POLL);
}

/* display.c's follow_up_poll and follow_up_draw. */
static void run_ui(void)
{
    const int what = s.ui[0];
    memmove(s.ui, s.ui + 1, sizeof s.ui - sizeof s.ui[0]);
    --s.ui_count;
    if (what == UI_POLL) {
        s.timer = 1;
        s.timer_ms = s.now / 10u + FM_FRAME_GAP_MS;
    } else if (what == UI_DRAW) {
        next(FM_FrameSchedule_due(&s.schedule, s.now / 10u));
    } else {
        ++s.keys;
        if (s.now - s.key_at > s.longest_key_wait) s.longest_key_wait = s.now - s.key_at;
    }
}

static void start_draw(void)
{
    s.queued = 0;
    s.schedule.rendering = 1;
    FM_FrameSchedule_begin(&s.schedule);
    /* display.c: a retained view waits for its flip, or for a request. */
    if ((s.shown && !s.unpaced && s.flip) || (!s.continuous && !s.schedule.requested)) {
        next(FM_FrameSchedule_end(&s.schedule, FM_FRAME_WAITED, s.shown, s.continuous, s.unpaced,
                                  s.now / 10u));
        return;
    }
    s.schedule.requested = 0;
    s.left = s.cost;
    ++s.frames;
}

static void finish_draw(void)
{
    const unsigned int before = s.missing;
    if (s.missing > s.stuck)
        s.missing = s.missing - s.stuck > s.per_frame ? s.missing - s.per_frame : s.stuck;
    if (before != s.missing && s.missing == s.stuck) s.work_done_at = s.now;
    if (s.always_defers) s.schedule.requested = 1;
    if (s.always_asks || Focal_ImageProgress_ask(&s.images, s.missing, s.missing, s.frames == 1u))
        next(FM_FrameSchedule_request(&s.schedule, FM_FRAME_FROM_DRAW));
    if (s.draws_pixels && s.shown) s.flip = 1;
    next(FM_FrameSchedule_end(&s.schedule, s.draws_pixels ? FM_FRAME_DREW : FM_FRAME_EMPTY,
                              s.shown, s.continuous, s.unpaced, s.now / 10u));
}

static void run(unsigned int until)
{
    for (; s.now < until; ++s.now) {
        if (s.shown && s.now % PERIOD == 0) {
            s.schedule.at_boundary = 1;
            s.flip = 0;
            next(FM_FrameSchedule_boundary(&s.schedule, s.continuous, s.now / 10u));
        }
        if (s.input && s.now % 1000u == 0)
            next(FM_FrameSchedule_request(&s.schedule, FM_FRAME_FROM_TASK));
        if (s.now % INTERRUPT == 0 && s.timer && s.now / 10u >= s.timer_ms) {
            s.timer = 0;
            post_ui(UI_DRAW);
        }
        if (s.key_every && s.now % s.key_every == 0 && !waits_for_ui(UI_KEY)) {
            s.key_at = s.now;
            post_ui(UI_KEY);
        }
        if (!s.left && s.queued) start_draw();
        ++s.usb_gap;
        if (s.left) {
            if (!--s.left) finish_draw();
            continue;
        }
        if (s.ui_count) { run_ui(); continue; }
        ++s.usb_time;
        if (s.usb_gap > s.longest_usb_gap) s.longest_usb_gap = s.usb_gap;
        s.usb_gap = 0;
    }
    if (s.usb_gap > s.longest_usb_gap) s.longest_usb_gap = s.usb_gap;
}

static void view(int shown, unsigned int missing, unsigned int stuck, unsigned int cost)
{
    memset(&s, 0, sizeof s);
    s.shown = shown;
    s.missing = missing;
    s.stuck = stuck;
    s.per_frame = 8;
    s.cost = cost;
    s.now = 1;
    next(FM_FrameSchedule_request(&s.schedule, FM_FRAME_FROM_TASK));
}

UTEST(frame_schedule, an_image_that_is_never_ready_ends_its_frames)
{
    for (int shown = 0; shown < 2; ++shown)
        for (int pixels = 0; pixels < 2; ++pixels) {
            view(shown, 1, 1, 30);
            s.draws_pixels = pixels;
            run(SECOND);
            /* The set is new, then it has not shrunk. */
            EXPECT_EQ(s.frames, 2u);
            EXPECT_LE(s.longest_usb_gap, 2u * 30u + 2u);
        }
}

UTEST(frame_schedule, images_that_arrive_are_all_drawn_without_input)
{
    for (int shown = 0; shown < 2; ++shown) {
        view(shown, 40, 0, 30);
        s.draws_pixels = 1;
        run(SECOND);
        EXPECT_EQ(s.missing, 0u);
        EXPECT_EQ(s.frames, 5u);
        /* One frame a refresh. */
        EXPECT_LE(s.work_done_at, 5u * PERIOD);
        /* And with one of them stuck the others still arrive. */
        view(shown, 40, 1, 30);
        s.draws_pixels = 1;
        run(SECOND);
        EXPECT_EQ(s.missing, 1u);
        EXPECT_LE(s.frames, 7u);
    }
}

UTEST(image_progress, a_repacked_atlas_does_not_end_the_frames_of_blank_images)
{
    struct Focal_ImageProgress images = {0};
    EXPECT_TRUE(Focal_ImageProgress_ask(&images, 12, 12, 1));
    /* Repacked: fewer blank, and the layers behind lost theirs. */
    EXPECT_TRUE(Focal_ImageProgress_ask(&images, 4, 19, 0));
    EXPECT_TRUE(Focal_ImageProgress_ask(&images, 0, 15, 0));
    EXPECT_TRUE(Focal_ImageProgress_ask(&images, 0, 7, 0));
    EXPECT_FALSE(Focal_ImageProgress_ask(&images, 0, 7, 0));
    /* Counts that swing between two states end within one swing. */
    for (unsigned int first = 0; first < 2u; ++first) {
        unsigned int frames = 0, blank = first;
        images = (struct Focal_ImageProgress){.pending = 3};
        while (frames < 100u && Focal_ImageProgress_ask(&images, blank, 2u - blank, 0)) {
            ++frames;
            blank = !blank;
        }
        EXPECT_LE(frames, 2u);
    }
}

/* Each draw is followed by most of a millisecond or more for the tasks below. */
UTEST(frame_schedule, a_draw_that_always_asks_leaves_time_for_the_tasks_below)
{
    enum { ASKS, DEFERS, CONTINUOUS, WAYS };
    for (int shown = 0; shown < 2; ++shown)
        for (int way = 0; way < WAYS; ++way)
            for (int pixels = 0; pixels < 2; ++pixels)
                for (int unpaced = 0; unpaced < 2; ++unpaced)
                    for (unsigned int cost = 1; cost <= 2u * PERIOD; ++cost) {
                        view(shown, 0, 0, cost);
                        s.always_asks = way == ASKS;
                        s.always_defers = way == DEFERS;
                        s.continuous = way == CONTINUOUS;
                        s.draws_pixels = pixels;
                        s.unpaced = unpaced;
                        run(SECOND);
                        EXPECT_GE(s.usb_time, s.frames * 8u);
                        EXPECT_LE(s.longest_usb_gap, cost + 3u);
                        EXPECT_LE(s.frames, SECOND / (cost + 8u) + 1u);
                        /* Hidden, what a deferred draw waits for brings the next. */
                        if (shown || way == ASKS) EXPECT_GE(s.frames, SECOND / (cost + 2u * PERIOD));
                        else EXPECT_EQ(s.frames, 1u);
                    }
}

/* A press waits for the draw that runs when it comes, never for the time the
 * tasks below are given. */
UTEST(frame_schedule, a_key_press_waits_for_one_draw_at_most)
{
    for (int shown = 0; shown < 2; ++shown)
        for (int pixels = 0; pixels < 2; ++pixels)
            for (int unpaced = 0; unpaced < 2; ++unpaced)
                for (unsigned int cost = 1; cost <= 2u * PERIOD; ++cost) {
                    view(shown, 0, 0, cost);
                    s.always_asks = 1;
                    s.draws_pixels = pixels;
                    s.unpaced = unpaced;
                    s.key_every = 373; /* at every phase of the draws and the interrupts */
                    run(2u * SECOND);
                    EXPECT_GE(s.keys, 2u * SECOND / (373u + cost));
                    EXPECT_LE(s.longest_key_wait, cost + 3u);
                }
}

UTEST(frame_schedule, requests_from_other_tasks_post_at_once)
{
    view(1, 0, 0, 30);
    s.draws_pixels = 1;
    s.input = 1;
    run(SECOND);
    EXPECT_EQ(s.frames, 10u);

    struct FM_FrameSchedule schedule = {.rendering = 1};
    FM_FrameSchedule_begin(&schedule);
    EXPECT_EQ(FM_FrameSchedule_request(&schedule, FM_FRAME_FROM_TASK), FM_FRAME_REST);
    EXPECT_EQ(FM_FrameSchedule_end(&schedule, FM_FRAME_EMPTY, 1, 0, 0, 5), FM_FRAME_POST);
    EXPECT_EQ(FM_FrameSchedule_request(&schedule, FM_FRAME_FROM_TASK), FM_FRAME_POST);
}

UTEST(frame_schedule, a_boundary_during_a_frame_is_not_lost)
{
    struct FM_FrameSchedule schedule = {.rendering = 1};
    FM_FrameSchedule_begin(&schedule);
    schedule.at_boundary = 1;
    /* Motion asks at the boundary; the boundary's end decides. */
    EXPECT_EQ(FM_FrameSchedule_request(&schedule, FM_FRAME_FROM_TASK), FM_FRAME_REST);
    EXPECT_EQ(FM_FrameSchedule_boundary(&schedule, 0, 20), FM_FRAME_REST);
    /* An empty frame has no flip to wait for, a drawn one has. */
    struct FM_FrameSchedule drew = schedule;
    EXPECT_EQ(FM_FrameSchedule_end(&schedule, FM_FRAME_EMPTY, 1, 0, 0, 25), FM_FRAME_ASK_UI);
    EXPECT_EQ(FM_FrameSchedule_end(&drew, FM_FRAME_DREW, 1, 0, 0, 25), FM_FRAME_REST);
    drew.at_boundary = 1;
    EXPECT_EQ(FM_FrameSchedule_boundary(&drew, 0, 38), FM_FRAME_POST);
    /* A presentation to report, with nothing drawing. */
    schedule = (struct FM_FrameSchedule){.at_boundary = 1};
    EXPECT_EQ(FM_FrameSchedule_boundary(&schedule, 1, 0), FM_FRAME_POST);
    schedule.at_boundary = 1;
    EXPECT_EQ(FM_FrameSchedule_boundary(&schedule, 0, 0), FM_FRAME_REST);
}

UTEST(frame_schedule, a_boundary_right_after_a_draw_goes_through_the_ui_task)
{
    struct FM_FrameSchedule schedule = {.rendering = 1};
    FM_FrameSchedule_begin(&schedule);
    EXPECT_EQ(FM_FrameSchedule_request(&schedule, FM_FRAME_FROM_DRAW), FM_FRAME_REST);
    /* The clock wraps between the two. */
    EXPECT_EQ(FM_FrameSchedule_end(&schedule, FM_FRAME_DREW, 1, 0, 0, ~0u), FM_FRAME_REST);
    EXPECT_EQ(schedule.requested, 1u);
    EXPECT_EQ(FM_FrameSchedule_boundary(&schedule, 0, 0), FM_FRAME_ASK_UI);
    EXPECT_EQ(FM_FrameSchedule_boundary(&schedule, 0, 1), FM_FRAME_POST);
}

UTEST_MAIN()
