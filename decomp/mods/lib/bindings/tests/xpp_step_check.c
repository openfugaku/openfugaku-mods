/* What a button press and a dial turn select next (../xpp/step.h). */
#include "utest.h"
#include "step.h"

UTEST(xpp_step, a_press_starts_a_numeric_list_again)
{
    EXPECT_EQ(2, xpp_binding_step(1, 3, 1, 1, XPP_STEP_PRESS));
    EXPECT_EQ(0, xpp_binding_step(2, 3, 1, 1, XPP_STEP_PRESS));
}

UTEST(xpp_step, a_turn_stops_at_the_ends_of_a_numeric_list)
{
    EXPECT_EQ(-1, xpp_binding_step(2, 3, 1, 1, XPP_STEP_TURN));
    EXPECT_EQ(-1, xpp_binding_step(0, 3, -1, 1, XPP_STEP_TURN));
    EXPECT_EQ(0, xpp_binding_step(1, 3, -1, 1, XPP_STEP_TURN));
}

UTEST(xpp_step, a_turn_goes_around_any_other_list)
{
    EXPECT_EQ(0, xpp_binding_step(2, 3, 1, 0, XPP_STEP_TURN));
    EXPECT_EQ(2, xpp_binding_step(0, 3, -1, 0, XPP_STEP_TURN));
}

UTEST(xpp_step, a_value_outside_the_list_steps_onto_its_near_end)
{
    EXPECT_EQ(0, xpp_binding_step(-1, 3, 1, 1, XPP_STEP_PRESS));
    EXPECT_EQ(2, xpp_binding_step(-1, 3, -1, 1, XPP_STEP_TURN));
    EXPECT_EQ(-1, xpp_binding_step(0, 0, 1, 0, XPP_STEP_PRESS));
}

UTEST_MAIN()
