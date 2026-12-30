/* Host checks for Fluid Kit's pure rounded-rectangle geometry.
 *
 * Ported from the pinned Fluid Kit source at
 * third_party/fluid-kit/packages/core/src/blur/blob.ts (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). Upstream `roundedBox` and `polygon` are the
 * source of truth; this file checks them at coordinates with hand-computed
 * answers and at points sampled around their edges.
 *
 * Header contract for core/blob.h:
 *
 *     struct Focal_FluidPoint { float x, y; };
 *     struct Focal_FluidBox { float x, y, width, height, radius; };
 *
 *     float Focal_FluidRoundedBox(float px, float py,
 *                                 struct Focal_FluidBox box);
 *     float Focal_FluidPolygon(float px, float py,
 *                              const struct Focal_FluidPoint *points,
 *                              unsigned int count);
 *
 * `Focal_FluidRoundedBox` returns the signed distance to the rounded
 * rectangle, negative inside. It uses the box's radius as given. The caller
 * normalizes a radius with `Focal_FluidBlobShapeRadius` (declared in
 * blob_check.c) before storing it in a blob shape; the distance helper itself
 * stays hot and allocation-free, like upstream. `Focal_FluidPolygon` returns
 * the signed distance to a closed polygon, negative inside, with the closing
 * edge from the last point back to the first. A polygon with fewer than one
 * point has no defined shape; the blob builder never passes one.
 *
 * The implementation belongs in core/blob.c. This check is deliberately pure
 * C: no Clay, DOM or renderer is involved.
 */
#include "Blob.h"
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

static struct Focal_FluidBox box(float x, float y, float width, float height,
                                float radius)
{
    struct Focal_FluidBox result = {x, y, width, height, radius};
    return result;
}

UTEST(fluid_geometry, rounded_box_distance)
{
    check_result = utest_result;
    struct Focal_FluidBox capsule = box(0, 0, 100, 40, 20);
    struct Focal_FluidBox square = box(10, 20, 80, 60, 0);

    /* Upstream capsule: x 0..100, y 0..40, radius 20. */
    expect_near(Focal_FluidRoundedBox(50, 20, capsule), -20, 1e-5f);
    expect_near(Focal_FluidRoundedBox(50, 0, capsule), 0, 1e-5f);
    expect_near(Focal_FluidRoundedBox(50, -3, capsule), 3, 1e-5f);
    expect_near(Focal_FluidRoundedBox(-2, 20, capsule), 2, 1e-5f);

    /* The rounded corner is a circle around (20, 20): its outside distance
     * is measured along the diagonal, not along x or y. */
    expect_near(Focal_FluidRoundedBox(20 - 20 / sqrtf(2.0f),
                                      20 - 20 / sqrtf(2.0f), capsule),
                0, 1e-4f);
    expect_near(Focal_FluidRoundedBox(20 - (20 + 10) / sqrtf(2.0f),
                                      20 - (20 + 10) / sqrtf(2.0f), capsule),
                10, 1e-4f);

    /* A square has no corner arcs: the corner region uses the same box
     * distance, and its diagonal outside point is sqrt(2) further out. */
    expect_near(Focal_FluidRoundedBox(10, 20, square), 0, 1e-5f);
    expect_near(Focal_FluidRoundedBox(5, 15, square), 5 * sqrtf(2.0f), 1e-4f);
    expect_near(Focal_FluidRoundedBox(50, 50, square), -30, 1e-5f);
}

UTEST(fluid_geometry, rounded_box_is_exact_around_the_outline)
{
    check_result = utest_result;
    struct Focal_FluidBox shape = box(12, 7, 36, 28, 9);
    unsigned int sample;

    /* Every point on the four straight sides is on the outline. */
    expect_near(Focal_FluidRoundedBox(30, 7, shape), 0, 1e-5f);
    expect_near(Focal_FluidRoundedBox(30, 35, shape), 0, 1e-5f);
    expect_near(Focal_FluidRoundedBox(12, 21, shape), 0, 1e-5f);
    expect_near(Focal_FluidRoundedBox(48, 21, shape), 0, 1e-5f);

    /* Moving perpendicular to a side by t changes the signed distance by t,
     * including through the outside and the inside. */
    for (sample = 1; sample <= 40; ++sample) {
        float t = (float)sample * 0.25f;
        expect_near(Focal_FluidRoundedBox(30, 7 - t, shape), t, 1e-4f);
        expect_near(Focal_FluidRoundedBox(30, 7 + t, shape), -t, 1e-4f);
    }
}

UTEST(fluid_geometry, polygon_distance)
{
    check_result = utest_result;
    const struct Focal_FluidPoint triangle[] = {
        {0, 0}, {10, 0}, {0, 10},
    };
    const struct Focal_FluidPoint concave[] = {
        {0, 0}, {40, 0}, {40, 40}, {20, 10}, {0, 40},
    };

    /* A right triangle: its hypotenuse is x + y = 10. */
    expect_near(Focal_FluidPolygon(2, 2, triangle, 3), -2, 1e-4f);
    expect_near(Focal_FluidPolygon(0, 0, triangle, 3), 0, 1e-5f);
    expect_near(Focal_FluidPolygon(10, 10, triangle, 3), 10 / sqrtf(2.0f), 1e-4f);
    expect_near(Focal_FluidPolygon(-2, 2, triangle, 3), 2, 1e-4f);

    /* The notch at (20, 10) leaves (20, 20) outside the polygon even though
     * it is inside its bounding box. */
    expect_near(Focal_FluidPolygon(20, 5, concave, 5), -5, 1e-4f);
    expect_near(Focal_FluidPolygon(20, 10, concave, 5), 0, 1e-5f);
    expect_near(Focal_FluidPolygon(20, 20, concave, 5), 5.5470019f, 1e-4f);
    expect_near(Focal_FluidPolygon(20, 40, concave, 5), 16.641006f, 1e-4f);
}

UTEST(fluid_geometry, polygon_is_signed_around_the_outline)
{
    check_result = utest_result;
    const struct Focal_FluidPoint diamond[] = {
        {30, 10}, {50, 30}, {30, 50}, {10, 30},
    };
    unsigned int sample;

    expect_near(Focal_FluidPolygon(30, 30, diamond, 4), -20 / sqrtf(2.0f), 1e-4f);
    expect_near(Focal_FluidPolygon(30, 10, diamond, 4), 0, 1e-5f);
    expect_near(Focal_FluidPolygon(50, 30, diamond, 4), 0, 1e-5f);
    expect_near(Focal_FluidPolygon(30, -5, diamond, 4), 15, 1e-4f);
    /* Moving down from the center toward the bottom corner increases the
     * depth along the diagonal. */
    for (sample = 1; sample <= 20; ++sample) {
        float y = 30.0f - (float)sample * 0.5f;
        expect_near(Focal_FluidPolygon(30, y, diamond, 4),
                    -(y - 10.0f) / sqrtf(2.0f), 1e-4f);
    }
}

UTEST_MAIN()
