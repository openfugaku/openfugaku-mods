/* Drive targets, phase estimates and scan limits over explicit inputs (include/af_math.h). */
#include "include/af_math.h"

int af_math_bound_target(int target, int lower, int upper, int offset, int *bounded)
{
    int internal, result = AF_MATH_TARGET_IN_RANGE;
    /* Not representable as a signed 16-bit position. */
    if (target < -32768 || target > 32767) return AF_MATH_TARGET_REJECTED;
    /* Unpublished or inverted limits: no safe interval exists. */
    if (lower > upper) return AF_MATH_TARGET_REJECTED;
    /* Widened arithmetic: an out-of-range input cannot wrap a 16-bit conversion. */
    internal = target + offset;
    if (internal < lower) { internal = lower; result = AF_MATH_TARGET_CLAMPED; }
    if (internal > upper) { internal = upper; result = AF_MATH_TARGET_CLAMPED; }
    *bounded = result == AF_MATH_TARGET_CLAMPED ? internal - offset : target;
    return result;
}

unsigned int af_math_pd_estimate(const struct af_math_pd_line *lines, unsigned int count, int *mean_defocus)
{
    unsigned int line, used = 0, clean = 0;
    int low = 32767, high = -32767;
    long long sum = 0;
    for (line = 0; line < count; ++line) {
        int shift = lines[line].shift_8_8;
        if ((lines[line].flags & ~AF_MATH_PD_ESTIMATE_FLAGS) || shift <= -30000 || shift >= 30000) continue;
        if (lines[line].flags == 0) ++clean;
        if (shift < low) low = shift;
        if (shift > high) high = shift;
        sum += lines[line].defocus_16_16;
        ++used;
    }
    /* Failed lines may supplement an estimate, but cannot establish it. */
    if (used < 2 || clean < 2 || high - low > 768) return 0;
    *mean_defocus = (int)(sum / ((long long)used * 65536));
    return used;
}

int af_math_far_target(int origin, int error, int threshold, int gain_permille, int *target)
{
    int magnitude = error < 0 ? -error : error;
    if (magnitude <= threshold) return 0;
    magnitude = threshold + (magnitude - threshold) * gain_permille / 1000;
    *target = origin + (error < 0 ? -magnitude : magnitude);
    return 1;
}

int af_math_clamp_scan(int start, int end, int limit, int *bounded_start, int *bounded_end)
{
    int low = start > limit ? limit : start, high = end > limit ? limit : end;
    *bounded_start = low;
    *bounded_end = high;
    /* Keep the scan when nothing changes or the clamp would collapse or reverse it (the whole scan lies beyond
     * the limit). */
    return !(start == end || low == high || ((end - start) ^ (high - low)) < 0 || (start == low && end == high));
}

int af_math_accumulate(unsigned int *sums, unsigned int *values, unsigned int count, unsigned int divisor)
{
    unsigned int index;
    for (index = 0; index < count; ++index) {
        if (values[index] > AF_MATH_SUM_LIMIT || sums[index] > AF_MATH_SUM_LIMIT - values[index]) return 0;
        sums[index] += values[index];
        values[index] = divisor == 1 ? sums[index] : sums[index] / divisor;
    }
    return 1;
}
