#include "utest.h"
#include "step_post.h"

static unsigned int now;

static unsigned int post_at(struct FM_FocalStepPost *post, unsigned int at)
{
    const unsigned int ticket = FM_FocalStepPost_request(post);
    if (ticket) FM_FocalStepPost_posted(post, ticket, at);
    return ticket;
}

/* Kit 151: a layout of up to 600 ms delays the queued step while the screen
 * keeps asking for steps. The step is posted once and nothing else is. */
UTEST(step_post, a_delayed_step_is_posted_once)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    ASSERT_NE(0u, post_at(&post, 0));
    for (now = 100; now < 2600; now += 100) {
        ASSERT_EQ(0u, FM_FocalStepPost_request(&post));
        ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
    }
    FM_FocalStepPost_start(&post);
    FM_FocalStepPost_finish(&post);
    ASSERT_NE(0u, post_at(&post, 2600));
}

/* A step that has not started by its deadline is an error, and is not
 * posted again. */
UTEST(step_post, an_unstarted_step_is_overdue_and_not_posted_again)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    ASSERT_NE(0u, post_at(&post, 1000));
    now = 1000 + FM_FOCAL_STEP_RUN_MS - 1;
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
    now = 1000 + FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(1, FM_FocalStepPost_overdue(&post, now, &waited));
    ASSERT_EQ(FM_FOCAL_STEP_RUN_MS, waited);
    ASSERT_EQ(0u, FM_FocalStepPost_request(&post));
}

/* Kit 152: a task read the clock at 18227 ms, another task posted the step
 * at 18228 ms, and the first then measured the wait from its older time:
 * -1 ms read as 65.5 s, a step "not run" that had just been posted. */
UTEST(step_post, a_step_posted_after_the_caller_read_the_time_is_not_overdue)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    const unsigned int read_before_post = 18227;
    ASSERT_NE(0u, post_at(&post, read_before_post + 1));
    ASSERT_EQ(0u, FM_FocalStepPost_request(&post));
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, read_before_post, &waited));
    ASSERT_EQ(0u, waited);
}

/* The deadline runs from the stamp taken after the post: a post not yet
 * stamped has no deadline, however old the poster's earlier read. */
UTEST(step_post, an_unstamped_post_is_not_overdue)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    ASSERT_NE(0u, FM_FocalStepPost_request(&post));
    now = 10 * FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
}

/* A poster preempted after its post stamps nothing once that step ran, not
 * even the next post another task made since. */
UTEST(step_post, a_late_stamp_does_not_move_a_later_posts_deadline)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    const unsigned int late = FM_FocalStepPost_request(&post);
    ASSERT_NE(0u, late);
    FM_FocalStepPost_start(&post);
    FM_FocalStepPost_finish(&post);
    ASSERT_NE(0u, post_at(&post, 5000));
    FM_FocalStepPost_posted(&post, late, 1000);
    now = 1000 + FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
    now = 5000 + FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(1, FM_FocalStepPost_overdue(&post, now, &waited));
}

/* A long step that started is not overdue. */
UTEST(step_post, a_running_step_is_not_overdue)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    ASSERT_NE(0u, post_at(&post, 0));
    FM_FocalStepPost_start(&post);
    now = 10 * FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
}

UTEST(step_post, a_refused_post_leaves_nothing_queued)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    ASSERT_NE(0u, FM_FocalStepPost_request(&post));
    FM_FocalStepPost_unposted(&post);
    now = FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
    ASSERT_NE(0u, FM_FocalStepPost_request(&post));
}

/* Nothing posted is never overdue, however long the runtime sat without a
 * root. */
UTEST(step_post, nothing_posted_is_not_overdue)
{
    struct FM_FocalStepPost post = {0};
    unsigned int waited;
    now = 100 * FM_FOCAL_STEP_RUN_MS;
    ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, now, &waited));
}

/* The stamp keeps 29 bits: a post across the 32-bit and 29-bit wraps waits
 * its whole run time, no more and no less. */
UTEST(step_post, the_deadline_holds_across_clock_wraps)
{
    static const unsigned int starts[] = {0u - 1000u, (1u << 29) - 1000u, 0u - 1u};
    unsigned int i, waited;
    for (i = 0; i < sizeof starts / sizeof starts[0]; ++i) {
        struct FM_FocalStepPost post = {0};
        ASSERT_NE(0u, post_at(&post, starts[i]));
        ASSERT_EQ(0, FM_FocalStepPost_overdue(&post, starts[i] + FM_FOCAL_STEP_RUN_MS - 1u, &waited));
        ASSERT_EQ(1, FM_FocalStepPost_overdue(&post, starts[i] + FM_FOCAL_STEP_RUN_MS, &waited));
        ASSERT_EQ(FM_FOCAL_STEP_RUN_MS, waited);
    }
}

UTEST_MAIN();
