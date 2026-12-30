#include "FluidMath.h"

#define HALF_PI 1.57079632679489661923f
#define QUARTER_PI 0.78539816339744830962f

float fluid_atan2(float y, float x)
{
    const float ax = fluid_abs(x), ay = fluid_abs(y);
    if (ax == 0 && ay == 0) return 0;
    const int steep = ay > ax;
    float z = steep ? ax / ay : ay / ax;
    float offset = 0;
    if (z > 0.41421356237309504880f) {
        z = (z - 1) / (z + 1);
        offset = QUARTER_PI;
    }

    /* atan(z) on [-tan(pi/8), tan(pi/8)], via the alternating series. */
    const float zz = z * z;
    float sum = 1.0f / 17.0f;
    sum = -1.0f / 15.0f + zz * sum;
    sum =  1.0f / 13.0f + zz * sum;
    sum = -1.0f / 11.0f + zz * sum;
    sum =  1.0f /  9.0f + zz * sum;
    sum = -1.0f /  7.0f + zz * sum;
    sum =  1.0f /  5.0f + zz * sum;
    sum = -1.0f /  3.0f + zz * sum;
    float angle = offset + z * (1 + zz * sum);
    if (steep) angle = HALF_PI - angle;
    if (x < 0) angle = 2 * HALF_PI - angle;
    return y < 0 ? -angle : angle;
}
