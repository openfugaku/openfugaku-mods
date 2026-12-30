/* Host checks for the rounded-corner masks: the shape of each kind, and
 * hashes of masks that fix every byte the renderer's atlas and the effects'
 * corner and backdrop textures upload. */
#include "focal_corner_mask.h"
#include "utest.h"

#include <stdint.h>
#include <string.h>

#define STRIDE 160u
static unsigned char pixels[STRIDE * STRIDE];

static unsigned char *clear(void)
{
    memset(pixels, 0xa5, sizeof pixels);
    return pixels;
}

static uint32_t hash(unsigned int width, unsigned int height)
{
    uint32_t h = 2166136261u;
    for (unsigned int y = 0; y < height; ++y)
        for (unsigned int x = 0; x < width; ++x) h = (h ^ pixels[y * STRIDE + x]) * 16777619u;
    return h;
}

static int untouched_outside(unsigned int width, unsigned int height)
{
    for (unsigned int y = 0; y < STRIDE; ++y)
        for (unsigned int x = 0; x < STRIDE; ++x)
            if ((x >= width || y >= height) && pixels[y * STRIDE + x] != 0xa5) return 0;
    return 1;
}

UTEST(corner_mask, circle_fills_toward_its_center)
{
    Focal_CornerMask_drawCircle(12, 0, clear(), STRIDE);
    EXPECT_TRUE(untouched_outside(12, 12));
    EXPECT_EQ(0, pixels[0]);
    EXPECT_EQ(255, pixels[11 * STRIDE + 11]);
    for (unsigned int y = 0; y < 12; ++y)
        for (unsigned int x = 1; x < 12; ++x) {
            EXPECT_LE(pixels[y * STRIDE + x - 1], pixels[y * STRIDE + x]);
            EXPECT_EQ(pixels[y * STRIDE + x], pixels[x * STRIDE + y]);
        }
}

UTEST(corner_mask, border_keeps_a_ring)
{
    Focal_CornerMask_drawCircle(16, 2, clear(), STRIDE);
    EXPECT_EQ(0, pixels[15 * STRIDE + 15]);
    EXPECT_EQ(255, pixels[15 * STRIDE + 0]);
    Focal_CornerMask_drawContinuous(16, 2, clear(), STRIDE);
    EXPECT_EQ(0, pixels[15 * STRIDE + 15]);
    EXPECT_EQ(255, pixels[15 * STRIDE + 0]);
}

UTEST(corner_mask, continuous_corner_is_symmetric)
{
    Focal_CornerMask_drawContinuous(40, 0, clear(), STRIDE);
    EXPECT_TRUE(untouched_outside(40, 40));
    EXPECT_EQ(0, pixels[0]);
    EXPECT_EQ(255, pixels[39 * STRIDE + 39]);
    for (unsigned int y = 0; y < 40; ++y)
        for (unsigned int x = 0; x < y; ++x)
            EXPECT_NEAR(pixels[y * STRIDE + x], pixels[x * STRIDE + y], 8);
}

UTEST(corner_mask, superellipse_restores_outside_the_curve)
{
    const float power = Focal_CornerMask_power(1);
    EXPECT_EQ(2.0f, power);
    Focal_CornerMask_drawSuperellipse(&(struct Focal_CornerSuperellipse){.width = 10, .height = 10,
                                   .rx = 10, .ry = 10, .power = power, .start = 0.5f,
                                   .x_step = 1, .y_step = 1}, clear(), STRIDE);
    EXPECT_TRUE(untouched_outside(10, 10));
    EXPECT_EQ(255, pixels[0]);
    EXPECT_EQ(0, pixels[9 * STRIDE + 9]);
    EXPECT_EQ((unsigned char)(Focal_CornerMask_restore(Focal_CornerMask_axis(3.5f, 10, power, 0),
                                                       Focal_CornerMask_axis(0.5f, 10, power, 0), 0) *
                                  255 + 0.5f),
              pixels[0 * STRIDE + 3]);
}

UTEST(corner_mask, ellipse_without_radius_is_a_square_edge)
{
    EXPECT_EQ(1.0f, Focal_CornerMask_ellipseCoverage(3, 3, 0, 0));
    EXPECT_EQ(0.5f, Focal_CornerMask_ellipseCoverage(0, 3, 0, 0));
    EXPECT_EQ(1.0f, Focal_CornerMask_ellipseCoverage(8, 8, 6, 6));
    EXPECT_EQ(0.0f, Focal_CornerMask_ellipseCoverage(-0.5f, -0.5f, 6, 6));
}

/* Every byte of these masks matched the generators this library replaced
 * (gl-renderer's atlas and the effects' textures) on 4104 masks. */
UTEST(corner_mask, bytes_are_fixed)
{
    Focal_CornerMask_drawCircle(64, 3, clear(), STRIDE);
    const uint32_t circle = hash(64, 64);
    Focal_CornerMask_drawContinuous(33, 0, clear(), STRIDE);
    const uint32_t continuous = hash(33, 33);
    Focal_CornerMask_drawSuperellipse(&(struct Focal_CornerSuperellipse){.width = 128, .height = 128,
                                   .rx = 140, .ry = 90, .power = Focal_CornerMask_power(-2.3f),
                                   .start = 0, .x_step = 140.0f / 127, .y_step = 90.0f / 127,
                                   .concave = 1}, clear(), STRIDE);
    const uint32_t superellipse = hash(128, 128);
    Focal_CornerMask_drawEllipse(45, 29, 10, 6, clear(), STRIDE);
    const uint32_t ellipse = hash(45, 29);
    EXPECT_EQ(0x95edb2edu, circle);
    EXPECT_EQ(0x0951a4d3u, continuous);
    EXPECT_EQ(0xdcd6ff4cu, superellipse);
    EXPECT_EQ(0xfb1c9d61u, ellipse);
}

UTEST_MAIN()
