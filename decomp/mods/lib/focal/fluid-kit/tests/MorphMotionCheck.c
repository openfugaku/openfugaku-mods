#include "MorphMotion.h"
#include "utest.h"

UTEST(morph, center_and_five_upstream_springs)
{
    float target[FOCAL_FLUID_MORPH_CHANNELS];
    Focal_FluidMorphTarget((struct Focal_FluidMorphBox){10, 20, 60, 40}, 1, target);
    EXPECT_EQ(40, target[FOCAL_FLUID_MORPH_X]);
    EXPECT_EQ(40, target[FOCAL_FLUID_MORPH_Y]);
    EXPECT_EQ(60, target[FOCAL_FLUID_MORPH_WIDTH]);
    EXPECT_EQ(40, target[FOCAL_FLUID_MORPH_HEIGHT]);
    EXPECT_EQ(1, target[FOCAL_FLUID_MORPH_PROGRESS]);

    const struct Focal_FluidSpringSet replace = {
        .per_channel = 1,
        .channel[FOCAL_FLUID_MORPH_HEIGHT] = {0.5f, 0.3f, 0.1f},
    };
    const struct Focal_FluidSpringSet grow = Focal_FluidMorphSprings(1, 0);
    const struct Focal_FluidSpringSet shrink = Focal_FluidMorphSprings(0, &replace);
    EXPECT_NEAR(0.53, grow.channel[FOCAL_FLUID_MORPH_Y].bounce, 0.00001);
    EXPECT_NEAR(0.30, grow.channel[FOCAL_FLUID_MORPH_PROGRESS].duration, 0.00001);
    EXPECT_NEAR(0.22, shrink.channel[FOCAL_FLUID_MORPH_PROGRESS].duration, 0.00001);
    EXPECT_NEAR(0.5, shrink.channel[FOCAL_FLUID_MORPH_HEIGHT].duration, 0.00001);
}

UTEST(morph, matches_share_a_center_in_both_directions)
{
    const struct Focal_FluidMorphBox small = {30, 230, 80, 40};
    const struct Focal_FluidMorphBox big = {60, 60, 210, 160};
    const struct Focal_FluidMorphBox icon = {8, 12, 16, 16};
    const struct Focal_FluidMorphBox artwork = {24, 18, 70, 60};
    const struct Focal_FluidMorphBox mid = {45, 145, 145, 100};
    const struct Focal_FluidMorphParts departure = Focal_FluidMorphParts(small, big, icon, artwork, small, 0);
    const struct Focal_FluidMorphParts arrival = Focal_FluidMorphParts(small, big, icon, artwork, big, 1);
    const struct Focal_FluidMorphParts forward = Focal_FluidMorphParts(small, big, icon, artwork, mid, 0.5f);
    const struct Focal_FluidMorphParts reverse = Focal_FluidMorphParts(big, small, artwork, icon, mid, 0.5f);
    EXPECT_NEAR(icon.x, departure.box[0].x, 0.00001);
    EXPECT_NEAR(icon.y, departure.box[0].y, 0.00001);
    EXPECT_NEAR(artwork.x, arrival.box[1].x, 0.00001);
    EXPECT_NEAR(artwork.y, arrival.box[1].y, 0.00001);
    EXPECT_EQ(1, departure.opacity[0]);
    EXPECT_EQ(0, departure.opacity[1]);
    EXPECT_NEAR(1, forward.opacity[0], 0.00001);
    EXPECT_NEAR(1, forward.opacity[1], 0.00001);
    EXPECT_EQ(0, arrival.opacity[0]);
    EXPECT_EQ(1, arrival.opacity[1]);
    EXPECT_NEAR(forward.box[0].x, reverse.box[1].x, 0.00001);
    EXPECT_NEAR(forward.box[0].y, reverse.box[1].y, 0.00001);
    EXPECT_NEAR(forward.box[0].x + forward.box[0].width / 2,
                forward.box[1].x + forward.box[1].width / 2, 0.00001);
}

UTEST(morph, omitted_match_appears_only_in_own_state)
{
    const struct Focal_FluidMorphBox small = {30, 230, 80, 40};
    const struct Focal_FluidMorphBox big = {60, 60, 210, 160};
    const struct Focal_FluidMorphBox title = {32, 50, 90, 20};
    const struct Focal_FluidMorphParts early = Focal_FluidMorphParts(
        small, big, (struct Focal_FluidMorphBox){0}, title, small, 0.5f);
    const struct Focal_FluidMorphParts final = Focal_FluidMorphParts(
        small, big, (struct Focal_FluidMorphBox){0}, title, big, 1);
    EXPECT_EQ(0, early.opacity[0]);
    EXPECT_EQ(0, early.opacity[1]);
    EXPECT_EQ(0, final.opacity[0]);
    EXPECT_EQ(1, final.opacity[1]);
    EXPECT_EQ(title.x, final.box[1].x);
}

UTEST(morph, larger_content_has_the_same_presentation_in_reverse)
{
    const struct Focal_FluidMorphBox small = {0, 0, 70, 42};
    const struct Focal_FluidMorphBox large = {20, 80, 240, 180};
    const struct Focal_FluidMorphContents start = Focal_FluidMorphContents(small, large, 0);
    const struct Focal_FluidMorphContents forward = Focal_FluidMorphContents(small, large, 0.2f);
    const struct Focal_FluidMorphContents reverse = Focal_FluidMorphContents(large, small, 0.8f);
    const struct Focal_FluidMorphContents end = Focal_FluidMorphContents(small, large, 1);
    EXPECT_EQ(0, start.small);
    EXPECT_EQ(1, reverse.small);
    EXPECT_EQ(1, start.opacity[0]);
    EXPECT_EQ(0, start.opacity[1]);
    EXPECT_NEAR(1.45, start.scale[1], 0.00001);
    EXPECT_EQ(0, start.blur[0]);
    EXPECT_EQ(14, start.blur[1]);
    EXPECT_GT(forward.opacity[0], 0);
    EXPECT_GT(forward.opacity[1], 0);
    EXPECT_NEAR(forward.opacity[0], reverse.opacity[1], 0.00001);
    EXPECT_NEAR(forward.opacity[1], reverse.opacity[0], 0.00001);
    EXPECT_NEAR(forward.scale[1], reverse.scale[0], 0.00001);
    EXPECT_EQ(0, forward.blur[0]);
    EXPECT_GT(forward.blur[1], 0);
    EXPECT_LT(forward.blur[1], 14);
    EXPECT_NEAR(forward.blur[1], reverse.blur[0], 0.00001);
    EXPECT_EQ(0, reverse.blur[1]);
    EXPECT_NEAR(forward.fill_progress, 1 - reverse.fill_progress, 0.00001);
    EXPECT_NEAR(forward.corner_progress, 1 - reverse.corner_progress, 0.00001);
    EXPECT_EQ(0, end.opacity[0]);
    EXPECT_EQ(1, end.opacity[1]);
    EXPECT_EQ(1, end.scale[1]);
    EXPECT_EQ(0, end.blur[1]);
}

UTEST(morph, shrink_hold_follows_the_width_spring)
{
    const struct Focal_FluidSpringSet defaults = Focal_FluidMorphSprings(0, 0);
    const struct Focal_FluidSpringSet width_override = {
        .per_channel = 1,
        .channel[FOCAL_FLUID_MORPH_WIDTH] = {.duration = 0.75f},
    };
    const struct Focal_FluidSpringSet custom = Focal_FluidMorphSprings(0, &width_override);
    EXPECT_NEAR(28.8, Focal_FluidMorphShrinkHoldMs(&defaults), 0.00001);
    EXPECT_NEAR(90, Focal_FluidMorphShrinkHoldMs(&custom), 0.00001);
}

UTEST(morph, lifted_pane_shrinks_during_the_first_thirty_five_percent)
{
    EXPECT_EQ(0, Focal_FluidMorphStubScale(0));
    EXPECT_EQ(0, Focal_FluidMorphStubScale(0.65f));
    EXPECT_NEAR(0.15625, Focal_FluidMorphStubScale(0.7375f), 0.00001);
    EXPECT_NEAR(0.5, Focal_FluidMorphStubScale(0.825f), 0.00001);
    EXPECT_NEAR(1, Focal_FluidMorphStubScale(1), 0.00001);
}

UTEST(morph, shape_uses_the_same_eased_progress_as_radii)
{
    const struct Focal_FluidMorphBox small = {0, 0, 52, 52};
    const struct Focal_FluidMorphBox large = {0, 0, 200, 130};
    const float forward = Focal_FluidMorphContents(small, large, 0.25f).corner_progress;
    const float reverse = Focal_FluidMorphContents(large, small, 0.75f).corner_progress;
    EXPECT_NEAR(1.156, Focal_FluidMorphCornerShape(1, 2, forward), 0.00001);
    EXPECT_NEAR(1.156, Focal_FluidMorphCornerShape(2, 1, reverse), 0.00001);
    EXPECT_NEAR(-0.687, Focal_FluidMorphCornerShape(-1, 1, forward), 0.00001);
    EXPECT_EQ(8, Focal_FluidMorphCornerShape(1, 400, 1));
}

UTEST(morph, corners_mix_independently_and_fit_the_moving_box)
{
    const struct Focal_FluidRadii from = {4, 8, 20, 12};
    const struct Focal_FluidRadii to = {36, 32, 4, 20};
    const struct Focal_FluidMorphContents style = Focal_FluidMorphContents(
        (struct Focal_FluidMorphBox){0, 0, 60, 40},
        (struct Focal_FluidMorphBox){0, 0, 120, 80}, 0.25f);
    const struct Focal_FluidRadii eased = Focal_FluidMorphRadii(from, to, 60, 80, style.corner_progress);
    EXPECT_NEAR(9, eased.top_left, 0.00001);
    EXPECT_NEAR(11.75, eased.top_right, 0.00001);
    EXPECT_NEAR(17.5, eased.bottom_right, 0.00001);
    EXPECT_NEAR(13.25, eased.bottom_left, 0.00001);

    const struct Focal_FluidRadii squeezed = Focal_FluidMorphRadii(from, to, 20, 40, 0.5f);
    EXPECT_NEAR(10, squeezed.top_left, 0.00001);
    EXPECT_NEAR(10, squeezed.top_right, 0.00001);
    EXPECT_NEAR(6, squeezed.bottom_right, 0.00001);
    EXPECT_NEAR(8, squeezed.bottom_left, 0.00001);
}

UTEST_MAIN();
