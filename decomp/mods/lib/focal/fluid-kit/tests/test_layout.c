#include "../core/LayoutMotion.h"
#include "motion_host.h"

/* The layout's springs are animations of its owned layer, so the checks run
 * in a toolkit (motion_host.h). */

static const struct Focal_FluidLayoutMotionOptions defaults = {0};

static const struct Focal_FluidLayoutTrack *item(const struct Focal_FluidLayoutMotion *layout,
                                                uint32_t key)
{
    for (unsigned int i = 0; i < sizeof layout->tracks / sizeof *layout->tracks; ++i)
        if (layout->tracks[i].key == key) return &layout->tracks[i];
    return 0;
}

/* Present the frame for `now_ms` and read the layout as that frame shows
 * it. */
static int layout_frame(struct Focal_FluidLayoutMotion *layout, double now_ms)
{
    host_frame(now_ms);
    return Focal_FluidLayoutMotion_follow(layout, now_ms);
}

MOTION_UTEST(layout, interrupted_reorder_keeps_position_and_velocity)
{
    struct Focal_FluidLayoutMotion layout = {0};
    Focal_FluidLayoutMotion_attach(&layout, host_layer());
    struct Focal_FluidLayoutTarget boxes[] = {{1, 0, 0, 80, 40}, {2, 0, 48, 80, 40}};
    Focal_FluidLayoutMotion_set(&layout, boxes, 2, &defaults, 1000);
    ASSERT_EQ(0, layout.moving);
    EXPECT_NEAR(88, layout.height.channels[0].position, 0.001);

    boxes[0].y = 48;
    boxes[1].y = 0;
    Focal_FluidLayoutMotion_set(&layout, boxes, 2, &defaults, 1016);
    ASSERT_TRUE(layout_frame(&layout, 1048));
    const struct Focal_FluidLayoutTrack *track = item(&layout, 1);
    ASSERT_TRUE(track != 0);
    const float position = track->motion.channels[LAYOUT_Y].position;
    const float speed = track->motion.channels[LAYOUT_Y].velocity;
    ASSERT_TRUE(position > 0 && position < 48 && speed > 0);

    boxes[0].y = 0;
    boxes[1].y = 48;
    Focal_FluidLayoutMotion_set(&layout, boxes, 2, &defaults, 1048);
    EXPECT_NEAR(position, track->motion.channels[LAYOUT_Y].position, 0.001);
    EXPECT_NEAR(speed, track->motion.channels[LAYOUT_Y].velocity, 0.001);
    for (unsigned int step = 1; step < 60; ++step)
        layout_frame(&layout, 1048 + step * 16);
    EXPECT_EQ(0, layout.moving);
    EXPECT_NEAR(0, track->motion.channels[LAYOUT_Y].position, 0.001);
    EXPECT_NEAR(48, item(&layout, 2)->motion.channels[LAYOUT_Y].position, 0.001);
}

MOTION_UTEST(layout, departure_can_reverse_and_final_exit_releases_track)
{
    struct Focal_FluidLayoutMotion layout = {0};
    Focal_FluidLayoutMotion_attach(&layout, host_layer());
    struct Focal_FluidLayoutTarget box = {7, 20, 44, 80, 40};
    Focal_FluidLayoutMotion_set(&layout, &box, 1, &defaults, 1000);
    Focal_FluidLayoutMotion_set(&layout, 0, 0, &defaults, 1016);
    EXPECT_NEAR(84, layout.height.channels[0].position, 0.001);
    ASSERT_TRUE(layout_frame(&layout, 1048));
    EXPECT_TRUE(layout.height.channels[0].position > 0 && layout.height.channels[0].position < 84);
    const struct Focal_FluidLayoutTrack *track = item(&layout, box.key);
    ASSERT_TRUE(track != 0);
    EXPECT_EQ(0, track->present);
    EXPECT_NEAR(44, track->motion.channels[LAYOUT_Y].position, 0.001);
    const float fading = Focal_FluidLayoutTrack_appearance(track).opacity;
    ASSERT_TRUE(fading > 0 && fading < 1);

    box.height = 112;
    Focal_FluidLayoutMotion_set(&layout, &box, 1, &defaults, 1048);
    EXPECT_TRUE(item(&layout, box.key) == track);
    EXPECT_TRUE(track->present);
    EXPECT_NEAR(fading, Focal_FluidLayoutTrack_appearance(track).opacity, 0.001);
    EXPECT_NEAR(112, track->motion.channels[LAYOUT_HEIGHT].goal, 0.001);
    EXPECT_NEAR(40, track->motion.channels[LAYOUT_HEIGHT].position, 0.001);
    Focal_FluidLayoutMotion_set(&layout, 0, 0, &defaults, 1048);
    for (unsigned int step = 1; step < 60; ++step)
        layout_frame(&layout, 1048 + step * 16);
    EXPECT_EQ(0, layout.moving);
    EXPECT_NEAR(0, layout.height.channels[0].position, 0.001);
    EXPECT_TRUE(item(&layout, box.key) == 0);
}

MOTION_UTEST(layout, instant_size_preserves_position_motion)
{
    struct Focal_FluidLayoutMotion layout = {0};
    Focal_FluidLayoutMotion_attach(&layout, host_layer());
    struct Focal_FluidLayoutTarget boxes[] = {{1, 0, 0, 80, 40}, {2, 0, 48, 80, 40}};
    Focal_FluidLayoutMotion_set(&layout, boxes, 2, &defaults, 1000);
    boxes[0].width = 104;
    boxes[0].height = 72;
    boxes[1].y = 80;
    Focal_FluidLayoutMotion_set(&layout, boxes, 2, &defaults, 1016);
    ASSERT_TRUE(layout_frame(&layout, 1048));
    const struct Focal_FluidLayoutTrack *first = item(&layout, 1);
    const struct Focal_FluidLayoutTrack *second = item(&layout, 2);
    ASSERT_TRUE(first && second);
    ASSERT_GT(first->motion.channels[LAYOUT_HEIGHT].velocity, 0);
    const float position = second->motion.channels[LAYOUT_Y].position;
    const float speed = second->motion.channels[LAYOUT_Y].velocity;
    ASSERT_TRUE(position > 48 && position < 80 && speed > 0);

    const struct Focal_FluidLayoutMotionOptions position_only = {.instant_size = 1};
    Focal_FluidLayoutMotion_set(&layout, boxes, 2, &position_only, 1048);
    EXPECT_NEAR(120, layout.height.channels[0].position, 0.001);
    EXPECT_NEAR(104, first->motion.channels[LAYOUT_WIDTH].position, 0.001);
    EXPECT_NEAR(72, first->motion.channels[LAYOUT_HEIGHT].position, 0.001);
    EXPECT_NEAR(0, first->motion.channels[LAYOUT_HEIGHT].velocity, 0.001);
    EXPECT_NEAR(position, second->motion.channels[LAYOUT_Y].position, 0.001);
    EXPECT_NEAR(speed, second->motion.channels[LAYOUT_Y].velocity, 0.001);
    ASSERT_TRUE(layout_frame(&layout, 1064));
    EXPECT_GT(second->motion.channels[LAYOUT_Y].position, position);
}

MOTION_UTEST(layout, one_presence_spring_drives_the_whole_appearance)
{
    struct Focal_FluidLayoutMotion layout = {0};
    Focal_FluidLayoutMotion_attach(&layout, host_layer());
    const struct Focal_FluidLayoutTarget box = {7, 20, 44, 80, 40};
    struct Focal_FluidTransition transition = Focal_FluidTransition_blurReplace(8, 0.9f);
    transition.has_y = 1;
    transition.y = 12;
    const struct Focal_FluidLayoutMotionOptions options = {.enter = &transition, .exit = &transition};
    Focal_FluidLayoutMotion_set(&layout, 0, 0, &options, 1000);
    Focal_FluidLayoutMotion_set(&layout, &box, 1, &options, 1016);
    const struct Focal_FluidLayoutTrack *track = item(&layout, box.key);
    ASSERT_TRUE(track != 0);
    struct Focal_FluidLayoutAppearance shown = Focal_FluidLayoutTrack_appearance(track);
    EXPECT_NEAR(8, shown.blur, 0.001);
    EXPECT_NEAR(0.9, shown.scale, 0.001);
    EXPECT_NEAR(0, shown.opacity, 0.001);
    EXPECT_NEAR(56, shown.y, 0.001);

    ASSERT_TRUE(layout_frame(&layout, 1048));
    shown = Focal_FluidLayoutTrack_appearance(track);
    ASSERT_TRUE(shown.opacity > 0 && shown.opacity < 1);
    const float away = 1 - shown.opacity;
    EXPECT_NEAR(away * 8, shown.blur, 0.001);
    EXPECT_NEAR(1 - away * 0.1, shown.scale, 0.001);
    EXPECT_NEAR(44 + away * 12, shown.y, 0.001);

    Focal_FluidLayoutMotion_set(&layout, 0, 0, &options, 1048);
    EXPECT_NEAR(shown.blur, Focal_FluidLayoutTrack_appearance(track).blur, 0.001);
    ASSERT_TRUE(layout_frame(&layout, 1100));
    const float leaving = Focal_FluidLayoutTrack_appearance(track).blur;
    Focal_FluidLayoutMotion_set(&layout, &box, 1, &options, 1100);
    EXPECT_NEAR(leaving, Focal_FluidLayoutTrack_appearance(track).blur, 0.001);
    for (unsigned int step = 1; step < 60; ++step)
        layout_frame(&layout, 1100 + 16 * step);
    EXPECT_NEAR(0, Focal_FluidLayoutTrack_appearance(track).blur, 0.001);
    EXPECT_EQ(0, layout.moving);
}

MOTION_UTEST(layout, blur_alone_keeps_a_departing_item_alive)
{
    struct Focal_FluidLayoutMotion layout = {0};
    Focal_FluidLayoutMotion_attach(&layout, host_layer());
    const struct Focal_FluidLayoutTarget box = {7, 20, 44, 80, 40};
    const struct Focal_FluidTransition blur = {.has_blur = 1, .blur = 8};
    const struct Focal_FluidLayoutMotionOptions options = {.exit = &blur};
    Focal_FluidLayoutMotion_set(&layout, &box, 1, &options, 1000);
    Focal_FluidLayoutMotion_set(&layout, 0, 0, &options, 1016);
    ASSERT_TRUE(layout_frame(&layout, 1048));
    const struct Focal_FluidLayoutTrack *track = item(&layout, box.key);
    ASSERT_TRUE(track != 0);
    EXPECT_GT(Focal_FluidLayoutTrack_appearance(track).blur, 0);
    EXPECT_NEAR(1, Focal_FluidLayoutTrack_appearance(track).opacity, 0.001);
    for (unsigned int step = 1; step < 60; ++step)
        layout_frame(&layout, 1048 + 16 * step);
    EXPECT_TRUE(item(&layout, box.key) == 0);
}

UTEST_MAIN();
