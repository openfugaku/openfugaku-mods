#include "fm_level_filter.h"

static int32_t median(const int16_t *samples)
{
    int32_t low = samples[0], high = samples[1], last = samples[2];
    if (low > high) {
        low = samples[1];
        high = samples[0];
    }
    if (last < low)
        return low;
    return last < high ? last : high;
}

void FM_LevelFilter_medians(const int16_t *x, const int16_t *y, const int16_t *z, int32_t medians[3])
{
    medians[0] = median(x);
    medians[1] = median(y);
    medians[2] = median(z);
}

bool FM_LevelFilter_magnitudeInRange(uint32_t square_sum, uint32_t low, uint32_t high)
{
    /* round(sqrt(s)) < low is s < (low - 1/2)^2, so s <= low^2 - low for integers, and
     * round(sqrt(s)) > high is s > high^2 + high. No square root is needed. */
    if (low != 0 && square_sum <= low * low - low)
        return false;
    return square_sum <= high * high + high;
}
