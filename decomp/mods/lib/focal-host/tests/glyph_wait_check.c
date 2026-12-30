#include "utest.h"
#include "glyph_wait.h"
#include "fm_post_deadline.h"

/* How long a job posted (and stamped) at `posted` has waited at `now`. */
static unsigned int job(int waiting, unsigned int now, unsigned int posted)
{
    struct FM_PostDeadline deadline = {0, 0};
    if (waiting) FM_PostDeadline_stamp(&deadline, FM_PostDeadline_arm(&deadline), posted);
    return FM_PostDeadline_waited(&deadline, now);
}

UTEST(glyph_wait, draws_blank_after_the_whole_wait_on_one_screen)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 1000, 7, 3, 0, job(0, 1000, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 2999, 7, 3, 0, job(0, 2999, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_LATE, FM_FocalGlyphWait_blank(&w, 3000, 7, 3, 0, job(0, 3000, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_DRAW, FM_FocalGlyphWait_blank(&w, 3100, 7, 3, 0, job(0, 3100, 0)));
    /* The next screen waits, and is late, again. */
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 3200, 7, 4, 0, job(0, 3200, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_LATE, FM_FocalGlyphWait_blank(&w, 5200, 7, 4, 0, job(0, 5200, 0)));
}

UTEST(glyph_wait, clock_wrap)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 0xfffffff0u, 7, 3, 0, job(0, 0xfffffff0u, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 500, 7, 3, 0, job(0, 500, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_LATE, FM_FocalGlyphWait_blank(&w, 2000, 7, 3, 0, job(0, 2000, 0)));
}

/* Kit 137: hidden frames held from 75.4 s; Q opened at 77.40 s on the same
 * content revision and failed at 77.50 s. */
UTEST(glyph_wait, a_new_screen_gets_the_whole_wait)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 75400, 7, 3, 0, job(0, 75400, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 77500, 7, 4, 0, job(0, 77500, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 79400, 7, 4, 0, job(0, 79400, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_LATE, FM_FocalGlyphWait_blank(&w, 79500, 7, 4, 0, job(0, 79500, 0)));
}

UTEST(glyph_wait, a_new_revision_gets_the_whole_wait)
{
    struct FM_FocalGlyphWait w = {0};
    (void)FM_FocalGlyphWait_blank(&w, 0, 7, 3, 0, job(0, 0, 0));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 2500, 8, 3, 0, job(0, 2500, 0)));
}

/* A posted job that has not started holds the frame for the whole wait and
 * then is late like any wait; past its own deadline it is an error. Nothing
 * is posted again. */
UTEST(glyph_wait, an_unstarted_job_fails_at_its_deadline)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 1000, 7, 3, 0, job(1, 1000, 1000)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 1300, 7, 3, 0, job(1, 1300, 1000)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_LATE, FM_FocalGlyphWait_blank(&w, 3000, 7, 3, 0, job(1, 3000, 1000)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_DRAW, FM_FocalGlyphWait_blank(&w, 5999, 7, 3, 0, job(1, 5999, 1000)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN, FM_FocalGlyphWait_blank(&w, 6000, 7, 3, 0, job(1, 6000, 1000)));
    /* Once started, the same age is no error. */
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_DRAW, FM_FocalGlyphWait_blank(&w, 6000, 7, 3, 0, job(0, 6000, 1000)));
}

/* Kit 152b Q: the renderer loaded the post, then read a clock earlier than
 * its stamp; now - posted wrapped and failed with "FocalUI glyph job not run"
 * 0x2FFFF at 59 s uptime. A stamp newer than `now` has not waited. */
UTEST(glyph_wait, a_job_stamped_after_the_clock_read_has_not_waited)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 59320, 7, 3, 2, job(1, 59320, 59321)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 59320, 7, 3, 2, job(1, 59320, 59330)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN, FM_FocalGlyphWait_blank(&w, 64330, 7, 3, 2, job(1, 64330, 59330)));
}

/* An owner change (eye sensor, standby) starts the wait again on the same
 * screen and revision. */
UTEST(glyph_wait, a_new_owner_generation_gets_the_whole_wait)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 0, 7, 3, 2, job(0, 0, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 1900, 7, 3, 3, job(0, 1900, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_HOLD, FM_FocalGlyphWait_blank(&w, 3800, 7, 3, 3, job(0, 3800, 0)));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_LATE, FM_FocalGlyphWait_blank(&w, 3900, 7, 3, 3, job(0, 3900, 0)));
}

/* The renderer wakes at the nearer deadline of a held frame. */
UTEST(glyph_wait, the_deadline_is_the_nearer_of_the_hold_and_the_job)
{
    struct FM_FocalGlyphWait w = {0};
    (void)FM_FocalGlyphWait_blank(&w, 1000, 7, 3, 0, job(1, 1000, 900));
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_MS - 200u, FM_FocalGlyphWait_deadline(&w, 1200, 1, 4700u));
    ASSERT_EQ(1900u, FM_FocalGlyphWait_deadline(&w, 4000, 0, 1900u));
    ASSERT_EQ(0u, FM_FocalGlyphWait_deadline(&w, 3000, 1, ~0u));
    ASSERT_EQ(~0u, FM_FocalGlyphWait_deadline(&w, 3000, 0, ~0u));
}

/* A frame in motion waits a fifth of a second, and not at all under a finger. */
UTEST(glyph_wait, a_moving_frame_holds_briefly_and_a_touched_one_never)
{
    struct FM_FocalGlyphWait w = {0};
    (void)FM_FocalGlyphWait_blank(&w, 1000, 7, 3, 0, 0);
    ASSERT_EQ(0, FM_FocalGlyphWait_holdMoving(&w, 1000, 1, 1));
    ASSERT_EQ(1, FM_FocalGlyphWait_holdMoving(&w, 1000, 1, 0));
    ASSERT_EQ(1, FM_FocalGlyphWait_holding(&w, 1199));
    ASSERT_EQ(0, FM_FocalGlyphWait_holding(&w, 1200));
    ASSERT_EQ(50u, FM_FocalGlyphWait_deadline(&w, 1150, 1, ~0u));
    ASSERT_EQ(0, FM_FocalGlyphWait_holdMoving(&w, 1200, 1, 0));
    /* A still frame has the whole wait, a finger on it or not. */
    ASSERT_EQ(1, FM_FocalGlyphWait_holdMoving(&w, 1200, 0, 1));
    ASSERT_EQ(1, FM_FocalGlyphWait_holding(&w, 2999));
}

/* A wait whose start is newer than the clock read has all of it left: a
 * deadline of 0 would wake the renderer at once, again and again. */
UTEST(glyph_wait, a_wait_newer_than_the_clock_read_has_its_whole_time_left)
{
    struct FM_FocalGlyphWait w = {0};
    (void)FM_FocalGlyphWait_blank(&w, 59321, 7, 3, 0, 0);
    ASSERT_EQ(FM_FOCAL_GLYPH_WAIT_MS, FM_FocalGlyphWait_deadline(&w, 59320, 1, ~0u));
    ASSERT_EQ(1, FM_FocalGlyphWait_holding(&w, 59320));
}

/* The job's deadline runs from its stamp, taken after the post; until then
 * it has its whole time left. */
UTEST(glyph_wait, an_unstamped_job_has_its_whole_time_left)
{
    struct FM_PostDeadline deadline = {0, 0};
    const unsigned int ticket = FM_PostDeadline_arm(&deadline);
    ASSERT_EQ(FM_FOCAL_GLYPH_JOB_RUN_MS, FM_PostDeadline_left(&deadline, 100000u, FM_FOCAL_GLYPH_JOB_RUN_MS));
    FM_PostDeadline_stamp(&deadline, ticket, 100000u);
    ASSERT_EQ(0u, FM_PostDeadline_left(&deadline, 100000u + FM_FOCAL_GLYPH_JOB_RUN_MS, FM_FOCAL_GLYPH_JOB_RUN_MS));
    FM_PostDeadline_clear(&deadline);
    ASSERT_EQ(~0u, FM_PostDeadline_left(&deadline, 0u, FM_FOCAL_GLYPH_JOB_RUN_MS));
}

UTEST(glyph_wait, holding_ends_with_the_wait)
{
    struct FM_FocalGlyphWait w = {0};
    ASSERT_EQ(0, FM_FocalGlyphWait_holding(&w, 0));
    (void)FM_FocalGlyphWait_blank(&w, 0xfffffc00u, 7, 3, 0, 0);
    ASSERT_EQ(1, FM_FocalGlyphWait_holding(&w, 0xfffffc00u + FM_FOCAL_GLYPH_WAIT_MS - 1u));
    ASSERT_EQ(0, FM_FocalGlyphWait_holding(&w, 0xfffffc00u + FM_FOCAL_GLYPH_WAIT_MS));
}

UTEST_MAIN();
