#ifndef FM_FILM_MATH_H
#define FM_FILM_MATH_H

/* Angles in degrees for the film editor's color models and drawings,
 * without the C math library. */

/* sin of `degrees` in [-180, 180], to about 1e-6. */
static inline float film_sin(float degrees)
{
    if (degrees > 90.0f) degrees = 180.0f - degrees;
    else if (degrees < -90.0f) degrees = -180.0f - degrees;
    const float r = degrees * 0.017453293f, r2 = r * r;
    return r * (1.0f - r2 / 6.0f * (1.0f - r2 / 20.0f * (1.0f - r2 / 42.0f * (1.0f - r2 / 72.0f))));
}

/* cos of `degrees` in [-180, 180]. */
static inline float film_cos(float degrees)
{
    return film_sin(degrees + 90.0f > 180.0f ? degrees - 270.0f : degrees + 90.0f);
}

/* The angle of (x, y) from the x axis toward the y axis, in (-180, 180],
 * to about 0.001 degrees; 0 at the origin. */
static inline float film_atan2(float y, float x)
{
    const float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax == 0.0f && ay == 0.0f) return 0.0f;
    const float z = ax > ay ? ay / ax : ax / ay, z2 = z * z;
    float a = z * (0.99997726f + z2 * (-0.33262347f + z2 * (0.19354346f +
              z2 * (-0.11643287f + z2 * (0.05265332f + z2 * -0.01172120f)))));
    a *= 57.29578f;
    if (ay > ax) a = 90.0f - a;
    if (x < 0) a = 180.0f - a;
    return y < 0 ? -a : a;
}

/* The square root of `value` >= 0, to float precision. */
static inline float film_sqrt(float value)
{
    if (value <= 0.0f) return 0.0f;
    float root = value > 1.0f ? value : 1.0f;
    for (int i = 0; i < 40; ++i) {
        const float next = 0.5f * (root + value / root);
        if (next >= root) break;
        root = next;
    }
    return root;
}

/* log2 of `value` > 0, to about 1e-5. */
static inline float film_log2(float value)
{
    if (value <= 0.0f) return -126.0f;
    union { float f; unsigned int u; } bits = {value};
    const int exponent = (int)((bits.u >> 23) & 255u) - 127;
    bits.u = (bits.u & 0x7fffffu) | 0x3f800000u;
    /* ln of the mantissa in [1, 2) by atanh's series. */
    const float z = (bits.f - 1.0f) / (bits.f + 1.0f), z2 = z * z;
    const float ln = 2.0f * z * (1.0f + z2 * (1.0f / 3.0f + z2 * (0.2f + z2 * (1.0f / 7.0f + z2 / 9.0f))));
    return (float)exponent + ln * 1.44269504f;
}

/* 2 to the power `value`, to about 1e-6 relative. */
static inline float film_exp2(float value)
{
    if (value < -126.0f) return 0.0f;
    if (value > 127.0f) value = 127.0f;
    int whole = (int)value;
    if ((float)whole > value) --whole;
    const float f = (value - (float)whole) * 0.69314718f;
    const float e = 1.0f + f * (1.0f + f * (0.5f + f * (1.0f / 6.0f + f * (1.0f / 24.0f + f * (1.0f / 120.0f + f / 720.0f)))));
    union { float f; unsigned int u; } scale = {.u = (unsigned int)(whole + 127) << 23};
    return e * scale.f;
}

#endif
