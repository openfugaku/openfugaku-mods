#include "Lift.h"
#include "utest.h"

UTEST(lift, upstream_spring_and_scale)
{
    const struct Focal_FluidSpring spring = Focal_FluidLiftSpring();
    EXPECT_NEAR(0.42, spring.duration, 0.00001);
    EXPECT_NEAR(0.18, spring.bounce, 0.00001);
    EXPECT_NEAR(1.04, FOCAL_FLUID_LIFT_SCALE, 0.00001);
    EXPECT_EQ(500, FOCAL_FLUID_LIFT_DELAY);
}

UTEST(lift, auto_chooses_below_then_above)
{
    const struct Focal_FluidLiftLayout top = Focal_FluidLiftPlace(
        (struct Focal_FluidLiftBox){30, 40, 80, 60}, 100, 80, 180, 124,
        440, 400, FOCAL_FLUID_LIFT_AUTO);
    EXPECT_EQ(20, top.preview.x);
    EXPECT_EQ(30, top.preview.y);
    EXPECT_EQ(20, top.menu.x);
    EXPECT_EQ(120, top.menu.y);

    const struct Focal_FluidLiftLayout bottom = Focal_FluidLiftPlace(
        (struct Focal_FluidLiftBox){330, 300, 80, 60}, 100, 80, 180, 124,
        440, 400, FOCAL_FLUID_LIFT_AUTO);
    EXPECT_EQ(320, bottom.preview.x);
    EXPECT_EQ(290, bottom.preview.y);
    EXPECT_EQ(240, bottom.menu.x);
    EXPECT_EQ(156, bottom.menu.y);
}

UTEST(lift, can_shift_the_lift_to_keep_both_inside)
{
    const struct Focal_FluidLiftLayout forced = Focal_FluidLiftPlace(
        (struct Focal_FluidLiftBox){3, 8, 60, 64}, 64, 64, 200, 130,
        440, 400, FOCAL_FLUID_LIFT_ABOVE);
    EXPECT_EQ(12, forced.menu.x);
    EXPECT_EQ(12, forced.menu.y);
    EXPECT_EQ(152, forced.preview.y);

    const struct Focal_FluidLiftLayout center = Focal_FluidLiftPlace(
        (struct Focal_FluidLiftBox){280, 135, 100, 130}, 100, 130, 200, 140,
        440, 400, FOCAL_FLUID_LIFT_AUTO);
    EXPECT_EQ(108, center.preview.y);
    EXPECT_EQ(248, center.menu.y);
    EXPECT_EQ(12, 400 - center.menu.y - center.menu.height);
}

UTEST(lift, overflowing_menu_keeps_the_preview_and_a_scroll_viewport_on_screen)
{
    const struct Focal_FluidLiftBox target = {40, 120, 100, 100};
    const struct Focal_FluidLiftLayout below = Focal_FluidLiftPlace(
        target, 130, 130, 200, 528, 320, 250, FOCAL_FLUID_LIFT_AUTO);
    EXPECT_TRUE(below.menu_scrolls);
    EXPECT_EQ(12, below.preview.y);
    EXPECT_EQ(152, below.menu.y);
    EXPECT_EQ(86, below.menu.height);
    EXPECT_EQ(238, below.menu.y + below.menu.height);

    const struct Focal_FluidLiftLayout above = Focal_FluidLiftPlace(
        target, 200, 250, 200, 528, 320, 250, FOCAL_FLUID_LIFT_ABOVE);
    EXPECT_TRUE(above.menu_scrolls);
    EXPECT_EQ(12, above.menu.y);
    EXPECT_EQ(44, above.menu.height);
    EXPECT_EQ(66, above.preview.y);
    EXPECT_EQ(238, above.preview.y + above.preview.height);
}
UTEST_MAIN();
