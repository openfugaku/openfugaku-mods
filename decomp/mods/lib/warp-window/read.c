#include "fm_warp_window.h"

/* Bounds that keep the arithmetic below in 32 bits: no stock packet comes
 * near them, and one that does reads as the whole source. */
#define WARP_DESTINATION_MAX 8192u
#define WARP_STEP_MAX (1u << 17)   /* scale << shift, Q12 */
#define WARP_GAIN_MAX (1u << 17)   /* G, Q16: |d| G below stays under 2^30 */
#define WARP_EXTENT_MAX 6144u
#define WARP_MARGIN_MAX 1024u      /* reach and center slack */

/* Twice the linear position of destination d, in source pixels, Q12:
 * limit + (2d - (D - 1)) * scale << shift (image_warp_build_parameters). */
struct FM_warp_span FM_warp_linear_span(const struct FM_warp_axis *axis)
{
    struct FM_warp_span span = {0, axis->source};
    int step, limit, low, high;
    if (!axis->length || !axis->destination || !axis->scale || axis->shift > 3 ||
        axis->destination > WARP_DESTINATION_MAX || axis->scale > WARP_STEP_MAX >> axis->shift ||
        axis->source_max > WARP_EXTENT_MAX)
        return span;
    step = (int)(axis->scale << axis->shift);
    limit = (int)(axis->source_max << 12);
    low = limit + (2 * (int)axis->start - (int)(axis->destination - 1)) * step;
    high = limit + (2 * (int)(axis->start + axis->length - 1) - (int)(axis->destination - 1)) * step;
    /* Halve, then round out to whole pixels (arithmetic shifts floor). */
    low >>= 13;
    high = -(-high >> 13);
    if (low > 0)
        span.first = (unsigned int)low;
    if (high + 1 < (int)axis->source)
        span.end = (unsigned int)(high + 1);
    if (span.end < span.first)
        span.end = span.first;
    return span;
}

void FM_warp_correction_reset(struct FM_warp_correction *correction, unsigned int center2_x,
                              unsigned int center2_y, unsigned int center_slack)
{
    correction->center2[0] = center2_x;
    correction->center2[1] = center2_y;
    correction->center_slack = center_slack;
    correction->low[0] = correction->low[1] = ~0u;
    correction->high[0] = correction->high[1] = 0;
}

/* gain (Q12, 16 bits) times sample (Q16), in Q16: the floor, or with round
 * 4095 the ceiling; past WARP_GAIN_MAX it only needs to stay past it. */
static unsigned int gain_q16(unsigned int gain, unsigned int sample, unsigned int round)
{
    if (sample >> 20)
        return ~0u;
    return (sample >> 12) * gain + (((sample & 4095u) * gain + round) >> 12);
}

void FM_warp_correction_add(struct FM_warp_correction *correction, unsigned int gain_x, unsigned int gain_y,
                            const unsigned int samples[31])
{
    unsigned int low = ~0u, high = 0, i, a;
    for (i = 0; i < 31; ++i) {
        if (samples[i] < low)
            low = samples[i];
        if (samples[i] > high)
            high = samples[i];
    }
    for (a = 0; a < 2; ++a) {
        unsigned int gain = (a ? gain_y : gain_x) & 0xffffu;
        unsigned int g = gain_q16(gain, low, 0);
        if (g < correction->low[a])
            correction->low[a] = g;
        g = gain_q16(gain, high, 4095u);
        if (g > correction->high[a])
            correction->high[a] = g;
    }
}

void FM_warp_correction_of_record(struct FM_warp_correction *correction, const unsigned int words[38])
{
    FM_warp_correction_reset(correction, words[5], words[6], 0);
    FM_warp_correction_add(correction, words[1], words[2], words + 7);
}

/* c + G (p - c) is affine in each of p, G and c, so its extremes over the
 * box of their ranges lie on the box's corners. */
struct FM_warp_span FM_warp_read_span(struct FM_warp_span linear, unsigned int axis,
                                      const struct FM_warp_correction *correction, unsigned int reach,
                                      unsigned int footprint, unsigned int extent)
{
    int first = (int)linear.first, last = (int)linear.end - 1;
    struct FM_warp_span span;
    if (linear.end <= linear.first)
        last = first;
    if (correction && correction->low[axis] <= correction->high[axis]) {
        int p[2] = {first - (int)reach, last + (int)reach};
        int c[2] = {(int)(correction->center2[axis] / 2) - (int)correction->center_slack,
                    (int)((correction->center2[axis] + 1) / 2) + (int)correction->center_slack};
        int low = 0, high = 0;
        unsigned int k;
        if (extent > WARP_EXTENT_MAX || linear.end > extent || correction->center2[axis] > 2 * WARP_EXTENT_MAX ||
            correction->center_slack > WARP_MARGIN_MAX || reach > WARP_MARGIN_MAX ||
            correction->high[axis] > WARP_GAIN_MAX) {
            span.first = 0;
            span.end = extent;
            return span;
        }
        for (k = 0; k < 8; ++k) {
            int d = p[k >> 1 & 1] - c[k >> 2];
            int g = (int)(k & 1 ? correction->high[axis] : correction->low[axis]);
            int q = c[k >> 2] + (d * g >> 16);                  /* floor */
            int r = c[k >> 2] + -(-(d * g) >> 16);              /* ceiling */
            if (!k || q < low)
                low = q;
            if (!k || r > high)
                high = r;
        }
        /* The warp rounds positions to Q12 and the radius to its sample
         * segment: one more pixel either way. */
        if (low - 1 < first)
            first = low - 1;
        if (high + 1 > last)
            last = high + 1;
    }
    first -= (int)footprint;
    last += (int)footprint;
    span.first = first < 0 ? 0 : (unsigned int)first;
    span.end = last + 1 > (int)extent ? extent : (unsigned int)(last + 1);
    if (span.end < span.first)
        span.end = span.first;
    return span;
}
