#include "utest.h"
#include "fm_elapsed.h"
#include "fm_post_deadline.h"

UTEST(elapsed, since_counts_forward_and_across_the_wrap)
{
    ASSERT_EQ(250u, FM_Elapsed_since(1250u, 1000u));
    ASSERT_EQ(300u, FM_Elapsed_since(100u, 0u - 200u));
}

/* Kit 152: a stamp 1 ms newer than the caller's clock read is not 65.5 s
 * (or 49.7 days) old. */
UTEST(elapsed, a_stamp_newer_than_now_has_waited_zero)
{
    ASSERT_EQ(0u, FM_Elapsed_since(18227u, 18228u));
    ASSERT_EQ(0, FM_Elapsed_waited(18227u, 18228u, 3000u));
    ASSERT_EQ(-1, FM_Elapsed_difference(18227u, 18228u));
}

UTEST(elapsed, masked_stamps_wrap_at_their_width)
{
    const uint32_t mask = ~0u >> 3;
    ASSERT_EQ(3000u, FM_Elapsed_sinceMasked(2000u, (mask - 999u) & mask, mask));
    ASSERT_EQ(0u, FM_Elapsed_sinceMasked(1000u, 1001u, mask));
}

UTEST(elapsed, deadlines_are_reached_across_the_wrap)
{
    const uint32_t deadline = FM_Elapsed_deadline(0u - 100u, 300u);
    ASSERT_EQ(200u, deadline);
    ASSERT_EQ(0, FM_Elapsed_reached(0u - 1u, deadline));
    ASSERT_EQ(1, FM_Elapsed_reached(200u, deadline));
    ASSERT_EQ(201u, FM_Elapsed_remaining(0u - 1u, deadline));
    ASSERT_EQ(0u, FM_Elapsed_remaining(500u, deadline));
}

UTEST(elapsed, left_of_a_wait_keeps_all_of_it_for_a_newer_stamp)
{
    ASSERT_EQ(2000u, FM_Elapsed_left(999u, 1000u, 2000u));
    ASSERT_EQ(1500u, FM_Elapsed_left(1500u, 1000u, 2000u));
    ASSERT_EQ(0u, FM_Elapsed_left(5000u, 1000u, 2000u));
    ASSERT_EQ(0u, FM_Elapsed_remainder(2500u, 2000u));
}

/* Caret.c added 2^32 by hand: the double frame clock wraps like the
 * camera's. */
UTEST(elapsed, the_double_clock_wraps_like_the_unsigned_one)
{
    ASSERT_EQ(300.0, FM_Elapsed_sinceMs(100.0, 4294967296.0 - 200.0));
    ASSERT_EQ(0.0, FM_Elapsed_sinceMs(100.0, 101.0));
    ASSERT_EQ(-1.0, FM_Elapsed_differenceMs(100.0, 101.0));
    ASSERT_EQ(16.5, FM_Elapsed_sinceMs(1000.5, 984.0));
}

UTEST(post_deadline, waits_only_once_stamped_and_until_cleared)
{
    struct FM_PostDeadline deadline = {0, 0};
    uint32_t ticket;
    ASSERT_EQ(0, FM_PostDeadline_waiting(&deadline));
    ASSERT_EQ(~0u, FM_PostDeadline_left(&deadline, 0u, 5000u));
    ticket = FM_PostDeadline_arm(&deadline);
    ASSERT_EQ(1, FM_PostDeadline_waiting(&deadline));
    ASSERT_EQ(0u, FM_PostDeadline_waited(&deadline, 99999u));
    ASSERT_EQ(5000u, FM_PostDeadline_left(&deadline, 99999u, 5000u));
    FM_PostDeadline_stamp(&deadline, ticket, 1000u);
    ASSERT_EQ(4000u, FM_PostDeadline_waited(&deadline, 5000u));
    ASSERT_EQ(1000u, FM_PostDeadline_left(&deadline, 5000u, 5000u));
    ASSERT_EQ(0u, FM_PostDeadline_waited(&deadline, 999u));
    FM_PostDeadline_clear(&deadline);
    ASSERT_EQ(0, FM_PostDeadline_waiting(&deadline));
}

/* A stamp for a post that already started, or for an older post, lands on
 * nothing. */
UTEST(post_deadline, a_late_stamp_lands_only_on_its_own_post)
{
    struct FM_PostDeadline deadline = {0, 0};
    const uint32_t first = FM_PostDeadline_arm(&deadline);
    uint32_t second;
    FM_PostDeadline_clear(&deadline);
    FM_PostDeadline_stamp(&deadline, first, 1000u);
    ASSERT_EQ(0, FM_PostDeadline_waiting(&deadline));
    second = FM_PostDeadline_arm(&deadline);
    FM_PostDeadline_stamp(&deadline, first, 1000u);
    ASSERT_EQ(0u, FM_PostDeadline_waited(&deadline, 9000u));
    FM_PostDeadline_stamp(&deadline, second, 8000u);
    ASSERT_EQ(1000u, FM_PostDeadline_waited(&deadline, 9000u));
}

UTEST_MAIN();
