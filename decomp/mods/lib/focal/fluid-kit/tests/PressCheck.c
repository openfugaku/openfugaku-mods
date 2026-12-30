/* Host checks for Fluid Kit's press feedback.
 *
 * Ported from the pinned Fluid Kit source at
 * third_party/fluid-kit/packages/core/src/blur/interaction.ts (MIT,
 * Copyright (c) 2026 Mikhail Mogilnikov). The checks cover the size scaling
 * (`giveOf`, `swellGiveOf`, `lightReachOf`), the rubber band and area-keeping
 * stretch, and a press's spring lifecycle. The springs are animations of the
 * pressed layer, so those checks run in a toolkit (motion_host.h).
 */
#include "Glass.h"
#include "motion_host.h"

#include <math.h>

static int *check_result;

#define CHECK(condition) do { \
    int *utest_result = check_result; \
    EXPECT_TRUE(condition); \
} while (0)

static int near(float actual, float expected, float tolerance)
{
    float difference = actual - expected;
    if (difference < 0.0f) difference = -difference;
    return difference <= tolerance;
}

static void expect_near(float actual, float expected, float tolerance)
{
    CHECK(near(actual, expected, tolerance));
}

static struct Focal_FluidPressBox box(float width, float height)
{
    struct Focal_FluidPressBox b = {width / 2, height / 2, width, height};
    return b;
}

/* Present the frame for `now_ms` and read the press as that frame shows
 * it. */
static int press_frame(struct Focal_FluidPress *press, double now_ms,
                       struct Focal_FluidPressTransform *out)
{
    host_frame(now_ms);
    return Focal_FluidPress_follow(press, now_ms, out);
}

MOTION_UTEST(fluid_press, size_scales_give_and_light)
{
    check_result = utest_result;
    struct Focal_FluidPressBox chip = box(24, 24);
    struct Focal_FluidPressBox panel = box(240, 240);
    struct Focal_FluidPressBox reference = box(72, 72);

    /* The reference box gives exactly 1; a big panel less, a tiny chip more. */
    expect_near(Focal_FluidPress_give(&reference), 1.0f, 1e-5f);
    CHECK(Focal_FluidPress_give(&chip) > 1.0f);
    CHECK(Focal_FluidPress_give(&panel) < 1.0f);
    CHECK(Focal_FluidPress_give(&chip) <= FOCAL_FLUID_PRESS_MAX_GIVE);
    CHECK(Focal_FluidPress_give(&panel) >= FOCAL_FLUID_PRESS_MIN_GIVE);

    /* Swell leans on size harder than the stretch does. */
    CHECK(Focal_FluidPress_swellGive(&chip) > Focal_FluidPress_give(&chip));
    CHECK(Focal_FluidPress_swellGive(&panel) > 0.15f);

    /* A small control floods with light; a big one gets a broad glow. */
    expect_near(Focal_FluidPress_lightReach(&reference), 79.2f, 1e-4f);
    expect_near(Focal_FluidPress_lightReach(&chip), 48.0f, 1e-4f);
    expect_near(Focal_FluidPress_lightReach(&panel), 220.0f, 1e-4f);

    /* A twofold ancestor transform changes screen geometry but keeps the local radius. */
    struct Focal_FluidPressBox scaled = box(144, 144);
    scaled.layout_width = scaled.layout_height = 72;
    struct Focal_FluidPress press = {0};
    Focal_FluidPress_attach(&press, host_layer());
    struct Focal_FluidPressTransform transform;
    const struct Focal_FluidGlassVariants variants = {.highlight = 1};
    CHECK(Focal_FluidPress_begin(&press, &scaled, &variants, 72, 72, 0, 0) == 0);
    press_frame(&press, 16, &transform);
    expect_near(transform.light_reach, 79.2f, 1e-4f);

    /* A heavier element follows slower and bounces less. */
    {
        struct Focal_FluidSpring follow = Focal_FluidPressStyle_defaults().follow;
        struct Focal_FluidSpring heavy = Focal_FluidPress_weigh(follow, 0.5f);
        CHECK(heavy.duration > follow.duration);
        CHECK(heavy.settle <= 0.7f);
    }
}

UTEST(fluid_press, rubber_band_and_area_keeping_stretch)
{
    check_result = utest_result;
    float sx, sy;

    /* The offset approaches the limit, and takes SOFTNESS px of drag to reach
     * half of it. */
    expect_near(Focal_FluidPress_rubber(0, 10), 0, 1e-6f);
    expect_near(Focal_FluidPress_rubber(48, 10), 5, 1e-5f);
    CHECK(Focal_FluidPress_rubber(1000, 10) > 9.0f);
    CHECK(Focal_FluidPress_rubber(1000, 10) < 10.0f);
    CHECK(Focal_FluidPress_rubber(-48, 10) < 0.0f);

    /* Stretching along x keeps the area: the y factor shrinks. */
    Focal_FluidPress_stretchScale(10, 0, &sx, &sy);
    CHECK(sx > 1.0f);
    CHECK(sy < 1.0f);
    expect_near(sx * sy, 1.0f, 1e-5f);
    Focal_FluidPress_stretchScale(0, 0, &sx, &sy);
    expect_near(sx, 1.0f, 1e-6f);
    expect_near(sy, 1.0f, 1e-6f);
}

MOTION_UTEST(fluid_press, press_runs_light_and_swell)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidPressBox b = box(72, 72);
    struct Focal_FluidPress press = {0};
    Focal_FluidPress_attach(&press, host_layer());
    struct Focal_FluidPressTransform out;
    int frame;

    variants.highlight = 1;
    variants.swell = 1;
    CHECK(Focal_FluidPress_begin(&press, &b, &variants, 36, 36, 0, 0) == 0);
    for (frame = 0; frame < 60; ++frame) {
        press_frame(&press, (double)(frame + 1) * (1000.0 / 60.0),
                                 &out);
    }
    CHECK(out.light > 0.9f);
    CHECK(out.scale_x >= 1.0f);
    expect_near(out.light_x, 50.0f, 1e-3f);
    expect_near(out.light_y, 50.0f, 1e-3f);

    /* Releasing outside cancels; releasing inside activates. */
    Focal_FluidPress_move(&press, 500, 500, 1100.0);
    CHECK(!Focal_FluidPress_end(&press, 0, 1100.0));
    Focal_FluidPress_begin(&press, &b, &variants, 36, 36, 0, 2000.0);
    CHECK(Focal_FluidPress_end(&press, 0, 2000.0));
    CHECK(!Focal_FluidPress_end(&press, 1, 2000.0));

    /* A release outside the box does not activate even with a still finger. */
    Focal_FluidPress_begin(&press, &b, &variants, 36, 36, 0, 3000.0);
    Focal_FluidPress_move(&press, 36, 200, 3000.0);
    CHECK(!Focal_FluidPress_end(&press, 0, 3000.0));
}

MOTION_UTEST(fluid_press, interactive_stretches_in_both_axes_by_default)
{
    struct Focal_FluidPress press = {0};
    Focal_FluidPress_attach(&press, host_layer());
    struct Focal_FluidPressTransform out;
    const struct Focal_FluidPressBox b = box(52, 52);
    struct Focal_FluidGlassVariants variants = {.interactive = 1};
    const float limit = FOCAL_FLUID_PRESS_MAX_OFFSET *
        Focal_FluidGlassVariants_defaults().stretch_strength * Focal_FluidPress_give(&b);
    ASSERT_EQ(0, Focal_FluidPress_begin(&press, &b, &variants, 26, 26, 0, 1000));
    Focal_FluidPress_move(&press, 59, 46, 1020);
    for (int time = 1036; time < 1480; time += 16) press_frame(&press, time, &out);
    EXPECT_NEAR(Focal_FluidPress_rubber(33, limit), out.x, 0.02);
    EXPECT_NEAR(Focal_FluidPress_rubber(20, limit), out.y, 0.02);

    variants.stretch = FOCAL_FLUID_STRETCH_X;
    ASSERT_EQ(0, Focal_FluidPress_begin(&press, &b, &variants, 26, 26, 0, 2000));
    Focal_FluidPress_move(&press, 59, 46, 2020);
    for (int time = 2036; time < 2480; time += 16) press_frame(&press, time, &out);
    EXPECT_NEAR(Focal_FluidPress_rubber(33, limit), out.x, 0.02);
    EXPECT_EQ(out.y, 0.0);
}

MOTION_UTEST(fluid_press, pane_strengths_scale_the_settled_transform)
{
    const struct Focal_FluidPressBox b = box(72, 72);
    const float strengths[] = {0.5f, 0.0f};
    for (unsigned i = 0; i < 2; ++i) {
        struct Focal_FluidPress press = {0};
        Focal_FluidPress_attach(&press, host_layer());
        struct Focal_FluidPressTransform out;
        const struct Focal_FluidGlassVariants variants = {
            .interactive = 1, .stretch = FOCAL_FLUID_STRETCH_X,
            .swell_scale = 1.25f, .stretch_strength = strengths[i], .has_stretch_strength = 1,
        };
        ASSERT_EQ(0, Focal_FluidPress_begin(&press, &b, &variants, 36, 36, 0, 0));
        Focal_FluidPress_move(&press, 84, 84, 10);
        for (int t = 16; t <= 1600; t += 16) press_frame(&press, t, &out);
        /* At one reference length of drag, the rubber band reaches half its limit. */
        EXPECT_NEAR(FOCAL_FLUID_PRESS_MAX_OFFSET * strengths[i] * 0.5f, out.x, 0.001);
        EXPECT_EQ(0.0f, out.y);
        EXPECT_NEAR(1.25f * 1.25f, out.scale_x * out.scale_y, 0.001);
        EXPECT_NEAR(1.0f, out.light, 0.001);
    }
}

MOTION_UTEST(fluid_press, pressing_again_keeps_the_settling_presentation_and_velocity)
{
    struct Focal_FluidPress press = {0};
    Focal_FluidPress_attach(&press, host_layer());
    const struct Focal_FluidGlassVariants variants = {.interactive = 1};
    const struct Focal_FluidPressBox b = box(100, 44);
    struct Focal_FluidPressTransform settling, caught;
    ASSERT_EQ(0, Focal_FluidPress_begin(&press, &b, &variants, 50, 22, 0, 1000));
    Focal_FluidPress_move(&press, 87, 22, 1020);
    for (int time = 1036; time < 1260; time += 16) press_frame(&press, time, 0);
    Focal_FluidPress_end(&press, 0, 1260);
    for (int time = 1276; time < 1340; time += 16) press_frame(&press, time, 0);
    press_frame(&press, 1340, &settling);
    const float swell_velocity = press.swell.channels[0].velocity;
    const float stretch_velocity = press.follow.channels[0].velocity;
    ASSERT_GT(settling.x, 0.0f);
    ASSERT_GT(settling.scale_x, 1.0f);
    ASSERT_LT(swell_velocity, 0.0f);
    ASSERT_LT(stretch_velocity, 0.0f);

    ASSERT_EQ(0, Focal_FluidPress_begin(&press, &b, &variants, 50, 22, 0, 1340));
    press_frame(&press, 1340, &caught);
    EXPECT_NEAR(settling.x, caught.x, 0.0001);
    EXPECT_NEAR(settling.scale_x, caught.scale_x, 0.0001);
    EXPECT_NEAR(settling.light, caught.light, 0.0001);
    EXPECT_NEAR(swell_velocity, press.swell.channels[0].velocity, 0.0001);
    EXPECT_NEAR(stretch_velocity, press.follow.channels[0].velocity, 0.0001);
    EXPECT_EQ(1.0f, press.swell.channels[0].goal);
    EXPECT_EQ(1.0f, press.light.channels[0].goal);

    Focal_FluidPress_setReducedMotion(&press, 1);
    press_frame(&press, 1340, &caught);
    EXPECT_EQ(0.0f, caught.x);
    EXPECT_EQ(1.0f, caught.scale_x);
    EXPECT_NEAR(settling.light, caught.light, 0.0001);
}

MOTION_UTEST(fluid_press, reduced_motion_keeps_the_highlight_only)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidPressBox b = box(72, 72);
    struct Focal_FluidPress press = {0};
    Focal_FluidPress_attach(&press, host_layer());
    struct Focal_FluidPressTransform out;

    variants.interactive = 1;
    Focal_FluidPress_setReducedMotion(&press, 1);
    Focal_FluidPress_begin(&press, &b, &variants, 36, 36, 0, 0);
    CHECK(press.light_on);
    CHECK(!press.swell_on);
    CHECK(!press.stretch_on);
    Focal_FluidPress_move(&press, 80, 70, 16.0);
    press_frame(&press, 100.0, &out);
    expect_near(out.x, 0.0f, 1e-6f);
    expect_near(out.y, 0.0f, 1e-6f);
    expect_near(out.scale_x, 1.0f, 1e-6f);
    CHECK(out.light > 0.0f);
}

MOTION_UTEST(fluid_press, touch_delays_the_pressed_state)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidPressBox b = box(72, 72);
    struct Focal_FluidPress press = {0};
    Focal_FluidPress_attach(&press, host_layer());
    struct Focal_FluidPressTransform out;

    variants.highlight = 1;
    Focal_FluidPress_begin(&press, &b, &variants, 36, 36, 1, 0);
    CHECK(!press.shown);
    press_frame(&press, 50.0, &out);
    CHECK(out.light < 0.1f);
    Focal_FluidPress_show(&press, 70.0);
    CHECK(press.shown);
    press_frame(&press, 250.0, &out);
    CHECK(out.light > 0.5f);
}

UTEST_MAIN()
