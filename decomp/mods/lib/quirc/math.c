/* Pure math helpers for the pinned quirc detector. */
#include <limits.h>
#include <stdint.h>

#include "private/math.h"

double FM_Quirc_sqrt(double value)
{
    if (value == 0)
        return 0;

    /* The input is a sum of squared positive, frame-bounded distances.
     * Halve the binary exponent for a close starting point. */
    union { double value; uint64_t bits; } estimate = { .value = value };
    estimate.bits = (estimate.bits >> 1) + UINT64_C(0x1ff8000000000000);
    for (int step = 0; step < 5; ++step)
        estimate.value = (estimate.value + value / estimate.value) * 0.5;
    return estimate.value;
}

double FM_Quirc_rint(double value)
{
    /* Degenerate perspective transforms can yield non-finite coordinates. */
    if (!(value >= INT32_MIN && value <= INT32_MAX))
        return INT32_MIN;
    int32_t integer = (int32_t)value;
    double fraction = value - integer;
    if (fraction > 0.5 || (fraction == 0.5 && integer % 2))
        return integer + 1;
    if (fraction < -0.5 || (fraction == -0.5 && integer % 2))
        return integer - 1;
    return integer;
}
