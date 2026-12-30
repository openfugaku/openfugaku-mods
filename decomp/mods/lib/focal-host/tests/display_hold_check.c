#include "utest.h"
#include "display_hold.h"

static unsigned int take(struct FM_FocalDisplayHoldWord *hold, enum FM_FocalDisplayHold next, unsigned int now)
{
    const unsigned int ticket = FM_FocalDisplayHold_take(hold, next);
    if (ticket) FM_FocalDisplayHold_stamp(hold, ticket, now);
    return ticket;
}

/* A hold re-taken while in force keeps its start; the owner ends it once it
 * has held the whole wait. */
UTEST(display_hold, a_hold_in_force_keeps_its_start)
{
    struct FM_FocalDisplayHoldWord hold = {0, 0};
    ASSERT_NE(0u, take(&hold, FM_FOCAL_DISPLAY_HELD, 1000));
    ASSERT_EQ(0u, take(&hold, FM_FOCAL_DISPLAY_HELD_TO_FRAME, 2500));
    ASSERT_EQ(FM_FOCAL_DISPLAY_HELD_TO_FRAME, FM_FocalDisplayHold_kind(&hold));
    ASSERT_EQ(FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS, FM_FocalDisplayHold_waited(&hold, 1000 + FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS));
}

/* Stock's frame ends a hold to the next frame, and the next hold starts
 * afresh. With the kind and start in two words, a take that saw the old
 * hold kept its start of 0 ms and was ended at 5000 ms at once. */
UTEST(display_hold, a_hold_after_stocks_frame_starts_afresh)
{
    struct FM_FocalDisplayHoldWord hold = {0, 0};
    ASSERT_NE(0u, take(&hold, FM_FOCAL_DISPLAY_HELD_TO_FRAME, 0));
    ASSERT_EQ(1, FM_FocalDisplayHold_stockFrame(&hold));
    ASSERT_EQ(FM_FOCAL_DISPLAY_FREE, FM_FocalDisplayHold_kind(&hold));
    ASSERT_NE(0u, take(&hold, FM_FOCAL_DISPLAY_HELD, 5000));
    ASSERT_EQ(100u, FM_FocalDisplayHold_waited(&hold, 5100));
    ASSERT_EQ(0, FM_FocalDisplayHold_stockFrame(&hold));
}

/* Until it is stamped a hold has waited 0, and a late stamp from a freed
 * hold lands on nothing. */
UTEST(display_hold, a_late_stamp_lands_only_on_its_own_hold)
{
    struct FM_FocalDisplayHoldWord hold = {0, 0};
    const unsigned int late = FM_FocalDisplayHold_take(&hold, FM_FOCAL_DISPLAY_HELD);
    ASSERT_EQ(0u, FM_FocalDisplayHold_waited(&hold, 100000));
    FM_FocalDisplayHold_free(&hold);
    ASSERT_NE(0u, take(&hold, FM_FOCAL_DISPLAY_HELD, 9000));
    FM_FocalDisplayHold_stamp(&hold, late, 1000);
    ASSERT_EQ(500u, FM_FocalDisplayHold_waited(&hold, 9500));
}

UTEST(display_hold, the_wait_holds_across_the_clock_wrap)
{
    struct FM_FocalDisplayHoldWord hold = {0, 0};
    ASSERT_NE(0u, take(&hold, FM_FOCAL_DISPLAY_HELD, 0u - 500u));
    ASSERT_EQ(FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS,
              FM_FocalDisplayHold_waited(&hold, FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS - 500u));
    ASSERT_EQ(0u, FM_FocalDisplayHold_waited(&hold, 0u - 501u));
}

UTEST_MAIN();
