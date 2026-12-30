/* Motion math; the contract is in include/focal_motion_math.h. */
#include "focal_motion_math.h"

#include <stdint.h>

/* ln 2 split so that a whole multiple of the high part is exact. */
#define LN2_HIGH 0.693145751953125f
#define LN2_LOW 0.00000142860682030942f

union float_bits { uint32_t bits; float value; };

static float floor_of(float x)
{
    float whole;
    /* All finite floats above 2^23 are already integral. */
    if (!(x > -8388608.0f && x < 8388608.0f)) return x;
    whole = (float)(int)x;
    return whole - (whole > x);
}

float Focal_expNegative(float x)
{
    int shift;
    float z, e;
    union float_bits scale;
    if (!(x > -87.0f)) return 0.0f;
    if (x >= 0.0f) return 1.0f;
    /* exp(x) = 2^-shift * exp(z), with z within ln(2)/2 of zero. */
    shift = (int)floor_of(-x * 1.44269504088896340736f + 0.5f);
    z = (x + (float)shift * LN2_HIGH) + (float)shift * LN2_LOW;
    e = 1.0f + z * (1.0f + z * (1.0f / 2.0f + z * (1.0f / 6.0f +
        z * (1.0f / 24.0f + z * (1.0f / 120.0f + z * (1.0f / 720.0f + z / 5040.0f))))));
    scale.bits = (uint32_t)(127 - shift) << 23;
    return e * scale.value;
}

struct Focal_SinCos Focal_sinCos(float x)
{
    struct Focal_SinCos result = {0.0f, 1.0f};
    int quadrant;
    float z, zz, s, c;
    if (x > 1048576.0f || x < -1048576.0f) {
        const float turns = floor_of(x * 0.15915494309189533577f);
        x -= turns * 6.28318530717958647692f;
    }
    if (!(x >= -1048576.0f && x <= 1048576.0f)) return result;
    /* Reduce to the nearest quadrant using a split pi/2, which retains a
     * small remainder. */
    quadrant = (int)floor_of(x * 0.63661977236758134308f + 0.5f);
    z = (x - (float)quadrant * 1.57079625129699707031f)
        - (float)quadrant * 0.00000007549789954843f;
    zz = z * z;
    /* Taylor polynomials on [-pi/4, pi/4]. */
    s = z + z * zz * (-1.0f / 6.0f + zz * (1.0f / 120.0f +
        zz * (-1.0f / 5040.0f + zz * (1.0f / 362880.0f))));
    c = 1.0f + zz * (-1.0f / 2.0f + zz * (1.0f / 24.0f +
        zz * (-1.0f / 720.0f + zz * (1.0f / 40320.0f - zz / 3628800.0f))));
    switch ((unsigned int)quadrant & 3u) {
    case 1: result.sin = c; result.cos = -s; break;
    case 2: result.sin = -s; result.cos = -c; break;
    case 3: result.sin = -c; result.cos = s; break;
    default: result.sin = s; result.cos = c; break;
    }
    return result;
}

float Focal_logPositive(float x)
{
    union float_bits parts;
    int exponent = 0;
    float s, ss, mantissa_log;
    if (!(x > 0.0f)) return -__builtin_inff();
    if (x > 3.4028234e38f) return x;
    parts.value = x;
    if (parts.bits < 0x00800000u) {
        /* A subnormal: scale it into the normal range first. */
        parts.value = x * 8388608.0f;
        exponent = -23;
    }
    /* x = 2^exponent * m, with m within a factor sqrt(2) of 1. */
    exponent += (int)(parts.bits >> 23) - 127;
    parts.bits = (parts.bits & 0x007fffffu) | 0x3f800000u;
    if (parts.value > 1.41421356237309504880f) {
        parts.value *= 0.5f;
        ++exponent;
    }
    /* ln(m) = 2 atanh(s), s = (m - 1) / (m + 1), |s| < 0.172. */
    s = (parts.value - 1.0f) / (parts.value + 1.0f);
    ss = s * s;
    mantissa_log = 2.0f * s * (1.0f + ss * (1.0f / 3.0f + ss * (1.0f / 5.0f +
        ss * (1.0f / 7.0f + ss / 9.0f))));
    return (float)exponent * LN2_HIGH + ((float)exponent * LN2_LOW + mantissa_log);
}

float Focal_squareRootSoftware(float x)
{
    union float_bits in = { 0 }, out = { 0 };
    uint32_t mantissa, root = 0, remainder = 0, bit;
    int exponent;
    in.value = x;
    if (in.bits == 0u || in.bits == 0x80000000u || (in.bits & 0x7f800000u) == 0x7f800000u)
        return x; /* zero keeps its sign; infinity and NaN pass through */
    if (in.bits & 0x80000000u) {
        out.bits = 0x7fc00000u; /* the default NaN, as the instruction gives */
        return out.value;
    }
    exponent = (int)(in.bits >> 23);
    mantissa = in.bits & 0x007fffffu;
    if (exponent == 0) { /* subnormal: normalize */
        exponent = 1;
        while (!(mantissa & 0x00800000u)) { mantissa <<= 1; --exponent; }
    } else {
        mantissa |= 0x00800000u;
    }
    exponent -= 127;
    if (exponent & 1) mantissa <<= 1; /* even exponent: sqrt(m * 2^2k) = sqrt(m) * 2^k */
    exponent >>= 1;
    /* 25 result bits (24 and a rounding bit) of sqrt(mantissa * 2^24), one at a time. */
    mantissa <<= 1;
    for (bit = 0x01000000u; bit; bit >>= 1) {
        uint32_t trial = remainder + bit;
        if (trial <= mantissa) {
            remainder = trial + bit;
            mantissa -= trial;
            root += bit;
        }
        mantissa <<= 1;
    }
    /* Round to nearest: the square root of a float is never exactly halfway. */
    if (mantissa) root += root & 1u;
    out.bits = (root >> 1) + 0x3f000000u + ((uint32_t)exponent << 23);
    return out.value;
}
