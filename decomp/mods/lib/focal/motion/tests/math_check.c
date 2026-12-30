/* Host checks for the motion math against the C library. */
#include "focal_motion_math.h"

#include "utest.h"
#include <math.h>

static double relative(double actual, double expected)
{
    const double scale = fabs(expected) > 1.0 ? fabs(expected) : 1.0;
    return fabs(actual - expected) / scale;
}

UTEST(motion_math, exp_negative_matches_exp)
{
    double worst = 0.0;
    float x;
    for (x = 0.0f; x > -86.9f; x -= 0.0137f) {
        const double expected = exp((double)x);
        const double error = fabs((double)Focal_expNegative(x) - expected) / expected;
        if (error > worst) worst = error;
    }
    EXPECT_LT(worst, 1e-6);
}

UTEST(motion_math, exp_negative_ends)
{
    EXPECT_EQ(Focal_expNegative(0.0f), 1.0f);
    EXPECT_EQ(Focal_expNegative(3.0f), 1.0f);
    EXPECT_EQ(Focal_expNegative(-87.0f), 0.0f);
    EXPECT_EQ(Focal_expNegative(-1e30f), 0.0f);
    EXPECT_EQ(Focal_expNegative(-(float)INFINITY), 0.0f);
    EXPECT_EQ(Focal_expNegative((float)NAN), 0.0f);
}

UTEST(motion_math, sin_cos_matches_sin_and_cos)
{
    double worst = 0.0;
    float x;
    for (x = -60.0f; x < 60.0f; x += 0.0113f) {
        const struct Focal_SinCos turn = Focal_sinCos(x);
        double error = fabs((double)turn.sin - sin((double)x));
        if (error > worst) worst = error;
        error = fabs((double)turn.cos - cos((double)x));
        if (error > worst) worst = error;
    }
    EXPECT_LT(worst, 2e-6);
}

UTEST(motion_math, sin_cos_ends)
{
    struct Focal_SinCos turn = Focal_sinCos(0.0f);
    EXPECT_EQ(turn.sin, 0.0f);
    EXPECT_EQ(turn.cos, 1.0f);
    turn = Focal_sinCos(3.0e6f);
    EXPECT_LT(fabs((double)turn.sin * turn.sin + (double)turn.cos * turn.cos - 1.0), 1e-5);
    turn = Focal_sinCos((float)INFINITY);
    EXPECT_EQ(turn.sin, 0.0f);
    EXPECT_EQ(turn.cos, 1.0f);
    turn = Focal_sinCos((float)NAN);
    EXPECT_EQ(turn.sin, 0.0f);
    EXPECT_EQ(turn.cos, 1.0f);
}

UTEST(motion_math, log_positive_matches_log)
{
    double worst = 0.0;
    float x;
    for (x = 1e-37f; x < 1e37f; x *= 1.0173f) {
        const double error = relative((double)Focal_logPositive(x), log((double)x));
        if (error > worst) worst = error;
    }
    for (x = 0.25f; x < 4.0f; x += 0.00071f) {
        const double error = fabs((double)Focal_logPositive(x) - log((double)x));
        if (error > worst) worst = error;
    }
    EXPECT_LT(worst, 1e-6);
}

UTEST(motion_math, log_positive_ends)
{
    EXPECT_EQ(Focal_logPositive(1.0f), 0.0f);
    EXPECT_LT(relative((double)Focal_logPositive(1e-42f), log((double)1e-42f)), 1e-4);
    EXPECT_TRUE(Focal_logPositive(0.0f) < -3e38f);
    EXPECT_TRUE(Focal_logPositive(-2.0f) < -3e38f);
    EXPECT_TRUE(Focal_logPositive((float)INFINITY) > 3e38f);
}

UTEST(motion_math, log_inverts_exp)
{
    float x;
    for (x = -80.0f; x < 0.0f; x += 0.37f)
        EXPECT_LT(fabs((double)Focal_logPositive(Focal_expNegative(x)) - (double)x), 2e-5);
}

UTEST(motion_math, square_root)
{
    float x;
    for (x = 1e-37f; x < 1e37f; x *= 1.00917f) EXPECT_EQ(Focal_squareRoot(x), sqrtf(x));
    EXPECT_EQ(Focal_squareRoot(0.0f), 0.0f);
    EXPECT_EQ(Focal_squareRoot(4.0f), 2.0f);
    EXPECT_EQ(Focal_squareRoot(2.25f), 1.5f);
}

UTEST(motion_math, software_square_root_matches_the_instruction)
{
    union { float value; unsigned int bits; } x, a, b;
    unsigned int bits, mismatches = 0;
    /* Every 251st float from the smallest subnormal to infinity, and both ends. */
    for (bits = 1u; bits < 0x7f800000u; bits += 251u) {
        x.bits = bits;
        a.value = Focal_squareRootSoftware(x.value);
        b.value = sqrtf(x.value);
        mismatches += a.bits != b.bits;
    }
    EXPECT_EQ(mismatches, 0u);
    x.bits = 0x7f7fffffu;
    EXPECT_EQ(Focal_squareRootSoftware(x.value), sqrtf(x.value));
    EXPECT_EQ(Focal_squareRootSoftware(0.0f), 0.0f);
    EXPECT_EQ(Focal_squareRootSoftware(4.0f), 2.0f);
    EXPECT_EQ(Focal_squareRootSoftware(2.25f), 1.5f);
    EXPECT_TRUE(Focal_squareRootSoftware((float)INFINITY) == (float)INFINITY);
    EXPECT_TRUE(Focal_squareRootSoftware(-1.0f) != Focal_squareRootSoftware(-1.0f));
}

UTEST_MAIN()
