#ifndef FOCAL_FLUID_MATH_H
#define FOCAL_FLUID_MATH_H

/* Float operations for the freestanding camera build. The solvers also use
 * them on the host and in Wasm so geometry uses the same formulas. The
 * exponential and trigonometry are Focal's (focal_motion_math.h). */
#define FLUID_INFINITY __builtin_inff()

static inline float fluid_abs(float x)
{
    return __builtin_fabsf(x);
}

static inline float fluid_min(float a, float b)
{
    return a < b ? a : b;
}

static inline float fluid_max(float a, float b)
{
    return a > b ? a : b;
}

static inline float fluid_floor(float x)
{
    /* All finite floats above 2^23 are already integral. */
    if (!(x > -8388608.0f && x < 8388608.0f)) return x;
    const float whole = (float)(int)x;
    return whole - (whole > x);
}

static inline float fluid_ceil(float x)
{
    return -fluid_floor(-x);
}

static inline float fluid_sqrt(float x)
{
    return __builtin_sqrtf(x);
}

float fluid_atan2(float y, float x);

#endif
