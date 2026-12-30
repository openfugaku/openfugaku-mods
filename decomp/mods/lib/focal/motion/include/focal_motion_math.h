#ifndef FOCAL_MOTION_MATH_H
#define FOCAL_MOTION_MATH_H

/* The exponential, trigonometry, logarithm and square root of Focal's
 * motion (../../MOTION.md, "Library"). The first three reduce their argument
 * to a short range and evaluate a polynomial there; the square root is the
 * processor's instruction, or the same rounding in integers. None calls a math library, so the camera, the
 * computer and the browser compute the same motion. */

struct Focal_SinCos { float sin, cos; };

/* exp(x) for x <= 0: 1 for x >= 0, and 0 below -87, where a term can no
 * longer affect a float. */
float Focal_expNegative(float x);
struct Focal_SinCos Focal_sinCos(float x);
/* The natural logarithm of x > 0; negative infinity for x <= 0. */
float Focal_logPositive(float x);
/* The square root of x >= 0, correctly rounded, computed with integers only.
 * Soft-float builds (the X-Processor 4 mods, whose task switch keeps no VFP
 * state) have no square root instruction and no math library. */
float Focal_squareRootSoftware(float x);
/* The square root of x >= 0: one instruction where the build has an FPU,
 * otherwise Focal_squareRootSoftware, which rounds the same way. */
static inline float Focal_squareRoot(float x)
{
#if defined(__arm__) && !defined(__ARM_FP)
    return Focal_squareRootSoftware(x);
#elif defined(__arm__)
    /* The instruction itself: __builtin_sqrtf keeps a call to sqrtf for errno
     * unless the unit is built with -fno-math-errno, which the X-Processor Pro
     * image build does not pass, and no library provides sqrtf. */
    float root;
    __asm__("vsqrt.f32 %0, %1" : "=t"(root) : "t"(x));
    return root;
#else
    return __builtin_sqrtf(x);
#endif
}

#endif
