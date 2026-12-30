#include "Drag.h"
#include "utest.h"

UTEST(drag, default_spring_matches_upstream)
{
    const struct Focal_FluidSpring spring = Focal_FluidDragSpring();
    EXPECT_NEAR(0.4, spring.duration, 0.00001);
    EXPECT_EQ(0, spring.bounce);
    EXPECT_EQ(0, spring.settle);
}

UTEST(drag, deceleration_changes_the_reached_stop)
{
    const struct Focal_FluidDragPoint snaps[] = {{0, 0}, {90, 0}, {180, 0}};
    const struct Focal_FluidDragPoint position = {76, 0};
    const struct Focal_FluidDragPoint speed = {300, 0};
    EXPECT_EQ(2, Focal_FluidDragSnap(snaps, 3, position, speed, FOCAL_FLUID_DRAG_DECELERATION));
    EXPECT_EQ(1, Focal_FluidDragSnap(snaps, 3, position, speed, 0.99f));
    EXPECT_EQ(1, Focal_FluidDragSnap(snaps, 3, position, speed, 0));
    /* 300 px/s keeping 0.99 of itself each millisecond: 300 / (-1000 ln 0.99). */
    EXPECT_NEAR(29.8498, Focal_FluidDragProject(speed.x, 0.99f), 0.001);
    EXPECT_EQ(0, Focal_FluidDragProject(speed.x, 0));
}

UTEST(drag, rubberband_and_inverse)
{
    const float shown = Focal_FluidDragBand(80, 120, FOCAL_FLUID_DRAG_RUBBERBAND);
    EXPECT_NEAR(32.19512, shown, 0.001);
    EXPECT_NEAR(80, Focal_FluidDragUnband(shown, 120, FOCAL_FLUID_DRAG_RUBBERBAND), 0.001);
    EXPECT_EQ(0, Focal_FluidDragBand(80, 120, 0));
}

UTEST(drag, opening_keeps_overshoot_as_content_scroll)
{
    struct Focal_FluidDragHandoff handoff = Focal_FluidDragHandoff(44, 12, 0);
    EXPECT_EQ(44, handoff.sheet);
    EXPECT_EQ(0, handoff.scroll);
    handoff = Focal_FluidDragHandoff(12, 12, 0);
    EXPECT_EQ(12, handoff.sheet);
    EXPECT_EQ(0, handoff.scroll);
    handoff = Focal_FluidDragHandoff(-23, 12, 0);
    EXPECT_EQ(12, handoff.sheet);
    EXPECT_EQ(35, handoff.scroll);
}

UTEST(drag, closing_consumes_list_offset_before_moving_the_sheet)
{
    struct Focal_FluidDragHandoff handoff = Focal_FluidDragHandoff(43, 12, 60);
    EXPECT_EQ(12, handoff.sheet);
    EXPECT_EQ(29, handoff.scroll);
    handoff = Focal_FluidDragHandoff(72, 12, 60);
    EXPECT_EQ(12, handoff.sheet);
    EXPECT_EQ(0, handoff.scroll);
    handoff = Focal_FluidDragHandoff(97, 12, 60);
    EXPECT_EQ(37, handoff.sheet);
    EXPECT_EQ(0, handoff.scroll);
}

UTEST_MAIN();
