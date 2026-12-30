#include "utest.h"
#include "../xp4/include/target/fm_focal_host_held_step.h"
#include "x70_menu.h"

static int next_result;
static int posts;
static void (*last)(void);

int x70_menu_post(void (*callback)(void))
{
    ++posts;
    last = callback;
    return next_result;
}

static void step(void) {}
static void other(void) {}

/* Post what an earlier test left held. */
static void reset(void)
{
    next_result = 0;
    FM_FocalHostXp4_postHeldStep();
    posts = 0;
    last = 0;
}

/* A full ui queue holds the step and reports success; the next retry point posts it. */
UTEST(held_step, a_full_queue_holds_the_step_and_retries_it)
{
    reset();
    next_result = -5;
    ASSERT_EQ(0, FM_FocalHostXp4_postStep(step));
    next_result = 0;
    last = 0;
    FM_FocalHostXp4_postHeldStep();
    ASSERT_TRUE(last == step);
}

/* Every post slot taken is the same refusal, and the step is posted once. */
UTEST(held_step, a_lone_refused_step_is_posted_once)
{
    reset();
    next_result = -16;
    ASSERT_EQ(0, FM_FocalHostXp4_postStep(step));
    next_result = 0;
    last = 0;
    FM_FocalHostXp4_postHeldStep();
    ASSERT_TRUE(last == step);
    posts = 0;
    FM_FocalHostXp4_postHeldStep();
    ASSERT_EQ(0, posts);
}

/* A retry that is refused again keeps the one held step. */
UTEST(held_step, a_refused_retry_keeps_the_step)
{
    reset();
    next_result = -5;
    ASSERT_EQ(0, FM_FocalHostXp4_postStep(step));
    FM_FocalHostXp4_postHeldStep();
    next_result = 0;
    last = 0;
    FM_FocalHostXp4_postHeldStep();
    ASSERT_TRUE(last == step);
}

/* Any other refusal is a real failure and is returned for the host to latch. */
UTEST(held_step, another_error_is_returned_not_held)
{
    reset();
    next_result = -22;
    ASSERT_EQ(-22, FM_FocalHostXp4_postStep(step));
    next_result = 0;
    posts = 0;
    FM_FocalHostXp4_postHeldStep();
    ASSERT_EQ(0, posts);
}

/* Other work never takes the place of the held step: it is refused. */
UTEST(held_step, other_work_does_not_replace_the_held_step)
{
    reset();
    next_result = -5;
    ASSERT_EQ(0, FM_FocalHostXp4_postStep(step));
    ASSERT_EQ(-5, FM_FocalHostXp4_postStep(other));
    next_result = 0;
    FM_FocalHostXp4_postHeldStep();
    ASSERT_TRUE(last == step);
}

UTEST_MAIN()
