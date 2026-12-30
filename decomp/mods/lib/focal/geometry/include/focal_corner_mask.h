#ifndef FOCAL_CORNER_MASK_H
#define FOCAL_CORNER_MASK_H

/* Rounded-corner masks: one quadrant of coverage bytes, its outer edges at
 * row 0 and column 0 and the corner's center past the last row and column,
 * rows `stride` bytes apart. The renderer's shape atlas and the effects'
 * corner and backdrop textures are all drawn here; the software preview
 * evaluates the same shapes per pixel through the point functions below.
 * Each shape is its own entry point, so an image links only the shapes it
 * draws. */

/* The largest circle or continuous corner. The browser's larger atlas sets its
 * own (tools/focalized_ui/web_target.py). */
#ifndef FOCAL_CORNER_MASK_RADIUS
#define FOCAL_CORNER_MASK_RADIUS 64
#endif
/* The widest superellipse mask. */
#define FOCAL_CORNER_MASK_SIZE 128

/* Inside coverage of a circle of `radius` (radius x radius texels), 16x16
 * samples a texel; `border` > 0 keeps only a ring that wide. */
void Focal_CornerMask_drawCircle(unsigned int radius, unsigned int border,
                                 unsigned char *pixels, unsigned int stride);
/* The same for the continuous (UIKit) corner of `size`. */
void Focal_CornerMask_drawContinuous(unsigned int size, unsigned int border,
                                     unsigned char *pixels, unsigned int stride);

/* Outside coverage of the superellipse |x|^power + |y|^power = 1 with radii
 * rx, ry: width x height texels sampled at start + i * x_step and
 * start + j * y_step. */
struct Focal_CornerSuperellipse {
    unsigned int width, height;
    float rx, ry, power, start, x_step, y_step;
    int concave;
};
void Focal_CornerMask_drawSuperellipse(const struct Focal_CornerSuperellipse *mask,
                                       unsigned char *pixels, unsigned int stride);

/* Outside coverage of an elliptical corner with radii rx, ry: width x height
 * texels over [-0.5, r + 0.5] on each axis, edge pixels filtered by the rim
 * table. */
void Focal_CornerMask_drawEllipse(unsigned int width, unsigned int height, float rx, float ry,
                                  unsigned char *pixels, unsigned int stride);

/* Superellipse: the power for a clip exponent, the distance term of one
 * axis, and the outside coverage of a point from its two terms. */
struct Focal_CornerAxis {
    float power, gradient;
};
float Focal_CornerMask_power(float exponent);
struct Focal_CornerAxis Focal_CornerMask_axis(float d, float radius, float power, int concave);

#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
static inline float Focal_CornerMask__sqrtf(float x)
{
#if defined(__arm__) && defined(__ARM_FP) && (__ARM_FP & 4)
    float root;
    __asm__("vsqrt.f32 %0, %1" : "=t"(root) : "t"(x));
    return root;
#elif defined(__arm__)
    /* Soft-float ARM targets link no sqrtf: scale into [1, 4) by powers of
     * four (exact) and take Newton iterations there. */
    float scaled = x, guess;
    int scale = 0, i;
    if (!(x > 0.0f)) return 0.0f;
    if (x > 3.4028234e38f) return x;
    while (scaled >= 4.0f) { scaled *= 0.25f; ++scale; }
    while (scaled < 1.0f) { scaled *= 4.0f; --scale; }
    guess = 0.5f * (scaled + 1.0f);
    for (i = 0; i < 6; ++i) guess = 0.5f * (guess + scaled / guess);
    while (scale > 0) { guess *= 2.0f; --scale; }
    while (scale < 0) { guess *= 0.5f; ++scale; }
    return guess;
#else
    return __builtin_sqrtf(x);
#endif
}
#else
#define Focal_CornerMask__sqrtf __builtin_sqrtf
#endif

static inline float Focal_CornerMask_restore(struct Focal_CornerAxis x, struct Focal_CornerAxis y,
                                             int concave)
{
    const float contour = (x.power + y.power - 1) * (concave ? -1 : 1);
    const float length = Focal_CornerMask__sqrtf(x.gradient * x.gradient + y.gradient * y.gradient);
    const float gradient = length < 1e-5f ? 1e-5f : length;
    const float restore = 0.5f + contour / gradient;
    return restore < 0 ? 0 : restore > 1 ? 1 : restore;
}

/* Ellipse: inside coverage of the pixel centered x, y from the two outer
 * edges, in pixels. */
float Focal_CornerMask_ellipseCoverage(float x, float y, float rx, float ry);
#endif

