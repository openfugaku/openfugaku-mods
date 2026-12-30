/* Host checks for Fluid Kit's corner fitting and corner shapes.
 *
 * Ported from the pinned Fluid Kit source at
 * third_party/fluid-kit/packages/core/src/box.ts (MIT, Copyright (c) 2026
 * Mikhail Mogilnikov). The checks cover the cases upstream's `fitRadii` and
 * `exponentOf` decide: a capsule's oversized radius, two corners sharing a
 * side, and every named corner shape.
 */
#include "Box.h"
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

static struct Focal_FluidRadii radii(float tl, float tr, float br, float bl)
{
    struct Focal_FluidRadii r = {tl, tr, br, bl};
    return r;
}

UTEST(fluid_box, radii_fit_a_capsule)
{
    check_result = utest_result;
    /* A CSS capsule's `9999px` corners fit to half the shorter side. */
    struct Focal_FluidRadii fitted = Focal_FluidRadii_fit(
        radii(9999, 9999, 9999, 9999), 120, 44);
    CHECK(near(fitted.top_left, 22, 1e-5f));
    CHECK(near(fitted.top_right, 22, 1e-5f));
    CHECK(near(fitted.bottom_right, 22, 1e-5f));
    CHECK(near(fitted.bottom_left, 22, 1e-5f));

    /* Radii that already fit do not change. */
    fitted = Focal_FluidRadii_fit(radii(12, 8, 6, 10), 120, 44);
    CHECK(near(fitted.top_left, 12, 1e-6f));
    CHECK(near(fitted.bottom_left, 10, 1e-6f));
}

UTEST(fluid_box, radii_shrink_by_one_factor)
{
    check_result = utest_result;
    /* The top side asks for 80 across a 40 wide box, so every corner halves. */
    struct Focal_FluidRadii fitted = Focal_FluidRadii_fit(
        radii(50, 30, 20, 10), 40, 100);
    CHECK(near(fitted.top_left, 25, 1e-5f));
    CHECK(near(fitted.top_right, 15, 1e-5f));
    CHECK(near(fitted.bottom_right, 10, 1e-5f));
    CHECK(near(fitted.bottom_left, 5, 1e-5f));

    /* The tighter side wins: the top's 55 in a 40 wide box, not the left's
     * 60 in a 22 tall one. */
    fitted = Focal_FluidRadii_fit(radii(40, 20, 15, 15), 40, 22);
    CHECK(near(fitted.top_left, 16, 1e-5f));
    CHECK(near(fitted.top_right, 8, 1e-5f));
    CHECK(near(fitted.bottom_right, 6, 1e-5f));
    CHECK(near(fitted.bottom_left, 6, 1e-5f));

    /* A zero side leaves a zero factor rather than dividing by zero. */
    fitted = Focal_FluidRadii_fit(radii(10, 10, 10, 10), 0, 0);
    CHECK(fitted.top_left == 0 && fitted.bottom_right == 0);
}

UTEST(fluid_box, corner_shapes_have_superellipse_exponents)
{
    check_result = utest_result;
    CHECK(Focal_FluidCornerShape_exponent(FOCAL_FLUID_CORNER_ROUND) == 1.0f);
    CHECK(Focal_FluidCornerShape_exponent(FOCAL_FLUID_CORNER_SQUIRCLE) == 2.0f);
    CHECK(Focal_FluidCornerShape_exponent(FOCAL_FLUID_CORNER_BEVEL) == 0.0f);
    CHECK(Focal_FluidCornerShape_exponent(FOCAL_FLUID_CORNER_SCOOP) == -1.0f);
    CHECK(Focal_FluidCornerShape_exponent(FOCAL_FLUID_CORNER_SQUARE) == 8.0f);
    CHECK(Focal_FluidCornerShape_exponent(FOCAL_FLUID_CORNER_NOTCH) == -8.0f);
}

UTEST_MAIN()
