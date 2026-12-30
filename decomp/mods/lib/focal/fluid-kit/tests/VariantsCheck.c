/* Host checks for Fluid Kit's glass material values.
 *
 * Ported from the pinned Fluid Kit source at
 * third_party/fluid-kit/packages/core/src/blur/variants.ts and the computed
 * custom properties in blur/liquid-blur.css (MIT, Copyright (c) 2026 Mikhail
 * Mogilnikov). The checks read the values the stylesheet computes for the
 * default, clear, tinted and lens variants in both themes.
 */
#include "Glass.h"
#include "../core/GlassVolume.h"
#include "utest.h"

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

UTEST(fluid_glass, defaults_match_the_stylesheet)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidGlassLook look;

    expect_near(variants.transparency, 0.5f, 1e-6f);
    expect_near(variants.depth, 0.5f, 1e-6f);
    expect_near(variants.merge, 18.0f, 1e-6f);
    expect_near(variants.hair, 1.0f, 1e-6f);
    expect_near(variants.tint_color.a, 255.0f, 1e-6f);
    expect_near(variants.highlight_size, 1.0f, 1e-6f);
    const struct Focal_FluidGlassVariants wide_light = {.highlight_size = 1.5f};
    const struct Focal_FluidGlassVariants wash_only = {.has_highlight_size = 1};
    expect_near(Focal_FluidGlassVariants_given(&wide_light).highlight_size, 1.5f, 1e-6f);
    expect_near(Focal_FluidGlassVariants_given(&wash_only).highlight_size, 0, 1e-6f);
    CHECK(!Focal_FluidGlassVariants_presses(&variants));

    Focal_FluidGlassVariants_resolve(&variants, 0, &look);
    /* Light theme: 0.72 fill alpha, 8 px blur, double depth. */
    expect_near(look.fill.r, 255.0f, 1e-4f);
    expect_near(look.fill.a, 0.72f * 255.0f, 1e-4f);
    expect_near(look.press_alpha, 0.8f, 1e-6f);
    expect_near(look.blur, 8.0f, 1e-5f);
    expect_near(look.saturate, 2.0f, 1e-6f);
    expect_near(look.depth_scale, 1.0f, 1e-6f);
    expect_near(look.shade, 0.06f, 1e-6f);
    expect_near(look.shade_size, 18.0f, 1e-6f);
    expect_near(look.glow, 0.20f, 1e-6f);
    expect_near(look.glow_size, 12.0f, 1e-6f);
    expect_near(look.rim_top, 0.50f, 1e-6f);
    expect_near(look.edge, 0.08f, 1e-6f);
    expect_near(look.shadow, 0.06f, 1e-6f);

    /* No variants given is the default material, as `variants()` is. */
    Focal_FluidGlassVariants_resolve(0, 0, &look);
    expect_near(look.fill.a, 0.72f * 255.0f, 1e-4f);
    expect_near(look.blur, 8.0f, 1e-5f);
    expect_near(look.depth_scale, 1.0f, 1e-6f);

    Focal_FluidGlassVariants_resolve(&variants, 1, &look);
    expect_near(look.press_alpha, 0.13f, 1e-6f);
    expect_near(look.fill.r, 58.0f, 1e-4f);
    expect_near(look.fill.a, 0.62f * 255.0f, 1e-4f);
    expect_near(look.blur, 10.0f, 1e-5f);
    expect_near(look.shadow, 0.0f, 1e-6f);
    expect_near(look.glow_size, 4.0f, 1e-6f);
}

UTEST(fluid_glass, clear_glass_is_transparent_and_blurs_less)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidGlassLook normal, clear, lens;

    Focal_FluidGlassVariants_resolve(&variants, 0, &normal);
    variants.transparency = 1.0f;
    variants.clear = 1;
    Focal_FluidGlassVariants_resolve(&variants, 0, &clear);
    CHECK(clear.fill.a < normal.fill.a);
    expect_near(clear.fill.a, 0.30f * 255.0f, 1e-4f);
    expect_near(clear.refraction, 0.0f, 1e-6f);
    expect_near(clear.blur, 8.0f * 0.6f, 1e-5f);

    variants.lens = 0.25f;
    Focal_FluidGlassVariants_resolve(&variants, 0, &lens);
    expect_near(lens.refraction, 6.0f, 1e-6f);
    expect_near(lens.blur, clear.blur * 0.75f, 1e-6f);
    expect_near(lens.fill.a, clear.fill.a, 1e-4f);

    /* A lens is the same glass with no blur. */
    variants.lens = 1;
    Focal_FluidGlassVariants_resolve(&variants, 0, &lens);
    expect_near(lens.refraction, 24.0f, 1e-6f);
    expect_near(lens.blur, 0.0f, 1e-6f);
    expect_near(lens.fill.a, clear.fill.a, 1e-4f);
}

UTEST(fluid_glass, morph_material_mix_keeps_large_endpoint_backdrop)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidGlassLook regular, tinted, mixed;
    variants.interactive = 0;
    Focal_FluidGlassVariants_resolve(&variants, 0, &regular);
    variants.tint = 1;
    Focal_FluidGlassVariants_resolve(&variants, 0, &tinted);
    tinted.blur = 3.0f;
    tinted.saturate = 1.25f;
    tinted.shadow = 0.42f;
    mixed = Focal_FluidGlassLook_mix(&regular, &tinted, 0.5f, &tinted);
    const float small_alpha = regular.fill.a / 255.0f * 0.5f;
    const float big_alpha = tinted.fill.a / 255.0f * 0.5f;
    const float composite_alpha = small_alpha + big_alpha * (1.0f - small_alpha);
    const float composite_red = (regular.fill.r * small_alpha + tinted.fill.r * big_alpha *
                                 (1.0f - small_alpha)) / composite_alpha;
    expect_near(mixed.fill.r, composite_red, 1e-4f);
    expect_near(mixed.fill.a, composite_alpha * 255.0f, 1e-4f);
    expect_near(mixed.blur, 3.0f, 1e-6f);
    expect_near(mixed.saturate, 1.25f, 1e-6f);
    expect_near(mixed.shadow, 0.42f, 1e-6f);
    mixed = Focal_FluidGlassLook_mix(&regular, &tinted, 0.0f, &tinted);
    expect_near(mixed.fill.r, regular.fill.r, 1e-4f);
    mixed = Focal_FluidGlassLook_mix(&regular, &tinted, 1.0f, &tinted);
    expect_near(mixed.fill.r, tinted.fill.r, 1e-4f);
}

UTEST(fluid_glass, tint_uses_the_tint_alpha)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidGlassLook look;

    variants.tint = 1;
    Focal_FluidGlassVariants_resolve(&variants, 0, &look);
    expect_near(look.fill.r, 0.0f, 1e-6f);
    expect_near(look.fill.g, 122.0f, 1e-4f);
    expect_near(look.fill.b, 255.0f, 1e-4f);
    expect_near(look.fill.a, 0.85f * 255.0f, 1e-4f);

    variants.transparency = 1.0f;
    variants.clear = 1;
    Focal_FluidGlassVariants_resolve(&variants, 0, &look);
    expect_near(look.fill.a, 0.85f * 0.6f * 255.0f, 1e-4f);
}

UTEST(fluid_glass, presses_and_group_style)
{
    check_result = utest_result;
    struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    struct Focal_FluidGlassGroupStyle group;

    CHECK(!Focal_FluidGlassVariants_presses(&variants));
    variants.highlight = 1;
    CHECK(Focal_FluidGlassVariants_presses(&variants));
    variants.highlight = 0;
    variants.stretch = FOCAL_FLUID_STRETCH_X;
    CHECK(Focal_FluidGlassVariants_presses(&variants));

    group = Focal_FluidGlassVariants_groupStyle(0.4f, 0.7f, 24.0f);
    expect_near(group.transparency, 0.4f, 1e-6f);
    expect_near(group.depth, 0.7f, 1e-6f);
    expect_near(group.merge, 24.0f, 1e-6f);
}

UTEST(fluid_glass_volume, composites_glow_over_shade_on_a_transparent_pane)
{
    check_result = utest_result;
    struct Focal_FluidGlassLook look;
    Focal_FluidGlassVariants_resolve(0, 0, &look);
    const Clay_Color transparent = {0};
    const Clay_Color shade = Focal_FluidGlassVolume_composite(&look, transparent, 0.5f, 0);
    const Clay_Color glow = Focal_FluidGlassVolume_composite(&look, transparent, 0, 0.25f);
    const Clay_Color both = Focal_FluidGlassVolume_composite(&look, transparent, 0.5f, 0.25f);
    expect_near(shade.r, 0, 1e-5f);
    expect_near(shade.a, 0.5f * 255, 1e-5f);
    expect_near(glow.r, 255, 1e-5f);
    expect_near(glow.a, 0.25f * 255, 1e-5f);
    expect_near(both.r, 102, 1e-5f);
    expect_near(both.a, 0.625f * 255, 1e-5f);
}

UTEST(fluid_glass_volume, follows_upstream_side_and_rim_falloff)
{
    check_result = utest_result;
    struct Focal_FluidGlassLook look;
    struct Focal_FluidGlassVolume volume;
    struct Focal_FluidBlob blob;
    const struct Focal_FluidShape pane = {0, 0, 120, 60, 0};
    const struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    Focal_FluidGlassVariants_resolve(&variants, 1, &look);
    ASSERT_EQ(0, Focal_FluidBlobBuild(&blob, &pane, 1, 18));
    Focal_FluidGlassVolume_init(&volume, &blob, &look);

    const Clay_Color center = Focal_FluidGlassVolume_color(&volume, 60, 30);
    expect_near(center.r, look.fill.r, 1e-5f);
    expect_near(center.a, look.fill.a, 1e-5f);
    const Clay_Color side = Focal_FluidGlassVolume_color(&volume, 0.5f, 30);
    const float shade = look.ends * powf(1 - 0.5f / look.reach, look.focus);
    const float fill_weight = look.fill.a * (1 - shade);
    expect_near(side.a, fill_weight + 255 * shade, 0.05f);
    expect_near(side.r, look.fill.r * fill_weight / side.a, 0.05f);

    const Clay_Color top = Focal_FluidGlassVolume_color(&volume, 60, 0.5f);
    const Clay_Color bottom = Focal_FluidGlassVolume_color(&volume, 60, 59.5f);
    EXPECT_GT(top.r, bottom.r);
    look.glow = 0;
    Focal_FluidGlassVolume_init(&volume, &blob, &look);
    const Clay_Color top_without_glint = Focal_FluidGlassVolume_color(&volume, 60, 0.5f);
    const Clay_Color bottom_without_glint = Focal_FluidGlassVolume_color(&volume, 60, 59.5f);
    EXPECT_LT(top_without_glint.r, top.r);
    expect_near(top_without_glint.r, bottom_without_glint.r, 1e-5f);
}

UTEST(fluid_glass_volume, keeps_merged_interior_free_of_an_old_side)
{
    check_result = utest_result;
    struct Focal_FluidGlassLook look;
    struct Focal_FluidGlassVolume volume;
    struct Focal_FluidBlob blob;
    const struct Focal_FluidShape panes[] = {{0, 0, 80, 60, 0}, {72, 0, 80, 60, 0}};
    const struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    Focal_FluidGlassVariants_resolve(&variants, 1, &look);
    ASSERT_EQ(0, Focal_FluidBlobBuild(&blob, panes, 2, 18));
    ASSERT_EQ(1, blob.loop_count);
    Focal_FluidGlassVolume_init(&volume, &blob, &look);
    const Clay_Color former_edge = Focal_FluidGlassVolume_color(&volume, 79.5f, 30);
    expect_near(former_edge.r, look.fill.r, 1e-5f);
    expect_near(former_edge.a, look.fill.a, 1e-5f);
}

UTEST(fluid_glass_volume, shades_the_join_by_the_contour_normal)
{
    check_result = utest_result;
    struct Focal_FluidGlassLook look;
    struct Focal_FluidGlassVolume volume;
    struct Focal_FluidBlob blob;
    const struct Focal_FluidShape panes[] = {{0, 0, 100, 40, 20}, {108, 0, 40, 40, 20}};
    const struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    Focal_FluidGlassVariants_resolve(&variants, 1, &look);
    look.glow = 0;
    ASSERT_EQ(0, Focal_FluidBlobBuild(&blob, panes, 2, 18));
    ASSERT_GT(blob.neck_count, 0);
    Focal_FluidGlassVolume_init(&volume, &blob, &look);

    /* This column is between the panes. Find its first pixel inside the neck. */
    const float x = 104;
    float y = 0.5f;
    for (; y < 20 && Focal_FluidBlobDistance(&blob, x, y) >= -0.5f; y += 1) {}
    ASSERT_LT(y, 20);
    struct Focal_FluidNearest edge;
    Focal_FluidBlobNearest(blob.edges, blob.edge_count, x, y, &edge);
    ASSERT_TRUE(edge.inside);
    ASSERT_LT(edge.distance, look.rows_reach);
    const float sx = look.ends * edge.normal_x * edge.normal_x *
        powf(1 - edge.distance / look.reach, look.focus);
    const float sy = look.rows * edge.normal_y * edge.normal_y *
        powf(1 - edge.distance / look.rows_reach, look.focus);
    const float unshaded = (1 - sx) * (1 - sy);
    const float alpha = look.fill.a * unshaded + 255 * (1 - unshaded);
    const Clay_Color join = Focal_FluidGlassVolume_color(&volume, x, y);
    expect_near(join.a, alpha, 0.05f);
    expect_near(join.r, look.fill.r * look.fill.a * unshaded / alpha, 0.05f);
}

/* Compare the accelerated pane field with the actual trimmed union outline,
 * including its live fillets. Bounds come from the built geometry, not a
 * normalized toy box; fractional samples exercise interpolation between pixels. */
static void compare_volume_nearest(const struct Focal_FluidShape *panes,
                                   unsigned int count, float merge,
                                   unsigned int loops, int has_neck)
{
    struct Focal_FluidBlob blob;
    struct Focal_FluidGlassLook look;
    struct Focal_FluidGlassVolume volume;
    const struct Focal_FluidGlassVariants variants = Focal_FluidGlassVariants_defaults();
    CHECK(Focal_FluidBlobBuild(&blob, panes, count, merge) == 0);
    CHECK(blob.edge_count > 0);
    CHECK(blob.loop_count == loops);
    CHECK((blob.neck_count > 0) == has_neck);
    Focal_FluidGlassVariants_resolve(&variants, 0, &look);
    Focal_FluidGlassVolume_init(&volume, &blob, &look);
    float max_distance_error = 0;
    unsigned int normal_samples = 0;
    /* Cover interior medial axes, exterior corners and both sides of joins. */
    for (unsigned int iy = 0; iy <= 72; ++iy) {
        const float y = blob.y - 9.375f + (blob.height + 18.75f) * iy / 72;
        for (unsigned int ix = 0; ix <= 96; ++ix) {
            const float x = blob.x - 9.625f + (blob.width + 19.25f) * ix / 96;
            struct Focal_FluidNearest expected, actual;
            Focal_FluidBlobNearest(blob.edges, blob.edge_count, x, y, &expected);
            Focal_FluidGlassVolume_nearest(&volume, x, y, &actual);
            const float error = fabsf(actual.distance - expected.distance);
            CHECK(isfinite(actual.distance));
            if (error > max_distance_error) max_distance_error = error;
        }
    }
    expect_near(max_distance_error, 0, 0.02f);

    /* Midpoints stay away from arc/line seams and sharp corners. Verify
     * uniqueness against the complete outline before comparing normals:
     * very thin necks can have another edge closer on the inward side.
     * Sign is checked here too: medial-axis ties in the reference have an
     * ambiguous inside flag even though their distance is well defined. */
    for (unsigned int i = 0; i < blob.edge_count; ++i) {
        const struct Focal_FluidEdge *edge = &blob.edges[i];
        float x, y, nx, ny;
        if (edge->line) {
            x = edge->x0 + edge->ex * 0.5f;
            y = edge->y0 + edge->ey * 0.5f;
            nx = edge->nx;
            ny = edge->ny;
        } else {
            const float cross = edge->ux0 * edge->uy1 - edge->uy0 * edge->ux1;
            const float dot = edge->ux0 * edge->ux1 + edge->uy0 * edge->uy1;
            float sweep = atan2f(cross, dot);
            if (edge->turn && sweep < 0) sweep += 6.28318530718f;
            if (!edge->turn && sweep > 0) sweep -= 6.28318530718f;
            const float angle = atan2f(edge->uy0, edge->ux0) + sweep * 0.5f;
            const float ux = cosf(angle), uy = sinf(angle);
            x = edge->cx + edge->radius * ux;
            y = edge->cy + edge->radius * uy;
            nx = edge->out ? ux : -ux;
            ny = edge->out ? uy : -uy;
        }
        const float offsets[] = {-0.75f, -0.125f, 0.125f, 0.75f};
        for (unsigned int j = 0; j < sizeof offsets / sizeof offsets[0]; ++j) {
            struct Focal_FluidNearest expected, actual;
            const float px = x + offsets[j] * nx, py = y + offsets[j] * ny;
            Focal_FluidBlobNearest(blob.edges, blob.edge_count, px, py, &expected);
            Focal_FluidGlassVolume_nearest(&volume, px, py, &actual);
            expect_near(actual.distance, expected.distance, 0.02f);
            if (near(expected.distance, fabsf(offsets[j]), 0.001f) &&
                expected.normal_x * nx + expected.normal_y * ny > 0.9999f) {
                CHECK(actual.inside == expected.inside);
                expect_near(actual.normal_x, expected.normal_x, 0.02f);
                expect_near(actual.normal_y, expected.normal_y, 0.02f);
                ++normal_samples;
            }
        }
    }
    CHECK(normal_samples >= 4);
}

UTEST(fluid_glass_volume, nearest_matches_fractional_circle)
{
    check_result = utest_result;
    const struct Focal_FluidShape panes[] = {{41.375f, 73.625f, 54.75f, 54.75f, 27.375f}};
    compare_volume_nearest(panes, 1, 18, 1, 0);
}

UTEST(fluid_glass_volume, nearest_matches_fractional_rounded_rectangle)
{
    check_result = utest_result;
    const struct Focal_FluidShape panes[] = {{31.125f, 84.375f, 137.5f, 63.75f, 13.625f}};
    compare_volume_nearest(panes, 1, 18, 1, 0);
}

UTEST(fluid_glass_volume, nearest_matches_overlapping_panes)
{
    check_result = utest_result;
    const struct Focal_FluidShape panes[] = {
        {38.375f, 95.125f, 91.75f, 58.5f, 17.375f},
        {117.625f, 102.875f, 76.25f, 53.75f, 9.625f}};
    compare_volume_nearest(panes, 2, 18, 1, 1);
}

UTEST(fluid_glass_volume, nearest_matches_both_sides_of_snap)
{
    check_result = utest_result;
    /* Equal circles snap when the two rolling-fillet centers are one
     * fillet diameter apart; the critical gap is smaller than merge. */
    const float radius = 31.375f, fillet = 9;
    const float snap_gap = 2 * (sqrtf((radius + fillet) * (radius + fillet) -
                                     fillet * fillet) - radius);
    const struct Focal_FluidShape joined[] = {
        {47.375f, 113.625f, 62.75f, 62.75f, 31.375f},
        {110.125f + snap_gap - 0.125f, 113.625f, 62.75f, 62.75f, 31.375f}};
    const struct Focal_FluidShape detached[] = {
        {47.375f, 113.625f, 62.75f, 62.75f, 31.375f},
        {110.125f + snap_gap + 0.125f, 113.625f, 62.75f, 62.75f, 31.375f}};
    compare_volume_nearest(joined, 2, 18, 1, 1);
    compare_volume_nearest(detached, 2, 18, 2, 0);
}

UTEST(fluid_glass_volume, nearest_matches_sharp_rectangle)
{
    check_result = utest_result;
    const struct Focal_FluidShape panes[] = {{23.375f, 81.625f, 116.25f, 47.75f, 0}};
    compare_volume_nearest(panes, 1, 18, 1, 0);
}

UTEST(fluid_glass_volume, nearest_matches_multiple_panes_with_distinct_radii)
{
    check_result = utest_result;
    const struct Focal_FluidShape panes[] = {
        {24.375f, 96.625f, 72.5f, 58.75f, 11.375f},
        {104.125f, 100.875f, 61.25f, 52.5f, 21.625f},
        {173.625f, 92.375f, 83.75f, 67.25f, 7.875f}};
    compare_volume_nearest(panes, 3, 18, 1, 1);
}

/* Independent analytic oracle: clip the unit pixel square against the
 * tangent half-plane, then integrate its area with the shoelace formula. */
static float tangent_pixel_area(float nx, float ny, float distance)
{
    const struct Focal_FluidPoint square[] = {
        {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    struct Focal_FluidPoint clipped[8];
    unsigned int count = 0;
    for (unsigned int i = 0; i < 4; ++i) {
        const struct Focal_FluidPoint a = square[i], b = square[(i + 1) % 4];
        const float da = nx * a.x + ny * a.y + distance;
        const float db = nx * b.x + ny * b.y + distance;
        if (da <= 0) clipped[count++] = a;
        if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
            const float t = da / (da - db);
            clipped[count++] = (struct Focal_FluidPoint){
                a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)};
        }
    }
    float twice_area = 0;
    for (unsigned int i = 0; i < count; ++i) {
        const struct Focal_FluidPoint a = clipped[i], b = clipped[(i + 1) % count];
        twice_area += a.x * b.y - a.y * b.x;
    }
    return fabsf(twice_area) * 0.5f;
}

UTEST(fluid_glass_volume, cached_aa_matches_analytic_tangent_pixel_area)
{
    check_result = utest_result;
    struct Focal_FluidBlob blob;
    struct Focal_FluidGlassVolume volume;
    /* Only fill contributes alpha; no glint, shading or exterior hairline. */
    const struct Focal_FluidGlassLook look = {.fill = {80, 120, 160, 255}};
    const struct Focal_FluidShape pane = {35.375f, 91.625f, 120, 72, 15.375f};
    ASSERT_EQ(0, Focal_FluidBlobBuild(&blob, &pane, 1, 18));
    Focal_FluidGlassVolume_init(&volume, &blob, &look);
    const float angles[] = {0, 45, 90, 17.3f, 63.7f, 117.3f, 198.1f, 287.6f, 333.3f};
    const float distances[] = {
        -0.8f, -0.70710678f, -0.5f, -0.3713f, -0.15625f, -0.0073f,
        0, 0.0073f, 0.15625f, 0.3713f, 0.5f, 0.70710678f, 0.8f};
    for (unsigned int i = 0; i < sizeof angles / sizeof angles[0]; ++i) {
        const float radians = angles[i] * 0.0174532925199433f;
        const float nx = cosf(radians), ny = sinf(radians);
        for (unsigned int j = 0; j < sizeof distances / sizeof distances[0]; ++j) {
            const float d = distances[j];
            const struct Focal_FluidNearest edge = {fabsf(d), nx, ny, d < 0};
            const Clay_Color color = Focal_FluidGlassVolume_edgeColor(&volume, &edge, 50, 100);
            const float expected = 255 * tangent_pixel_area(nx, ny, d);
            /* The cached mask stores coverage in units of 1/254 and interpolates both
             * angle and phase; allow at most one alpha level of error. */
            expect_near(color.a, expected, 1.0f);
        }
    }
}

UTEST_MAIN()
