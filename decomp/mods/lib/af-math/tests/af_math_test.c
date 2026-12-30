/* lib/af-math on the host. The minimum and quality values are pinned from the af mod's
 * donor math before it moved here, run on the same inputs. */
#include <stdio.h>
#include <string.h>

#include "af_math.h"

static int failures;

static void expect(const char *name, long long got, long long want)
{
    if (got == want) return;
    fprintf(stderr, "%s: got %lld, want %lld\n", name, got, want);
    ++failures;
}

static void bound(void)
{
    int bounded = 12345;
    expect("in range", af_math_bound_target(100, -200, 300, 10, &bounded), AF_MATH_TARGET_IN_RANGE);
    expect("in range keeps the target", bounded, 100);
    /* 295 + 10 lies beyond 300: driven to the limit, in the target's own frame. */
    expect("upper clamp", af_math_bound_target(295, -200, 300, 10, &bounded), AF_MATH_TARGET_CLAMPED);
    expect("upper clamp target", bounded, 290);
    expect("lower clamp", af_math_bound_target(-250, -200, 300, -10, &bounded), AF_MATH_TARGET_CLAMPED);
    expect("lower clamp target", bounded, -190);
    bounded = 7;
    expect("beyond s16", af_math_bound_target(40000, -200, 300, 0, &bounded), AF_MATH_TARGET_REJECTED);
    expect("inverted limits", af_math_bound_target(0, 300, -200, 0, &bounded), AF_MATH_TARGET_REJECTED);
    expect("a rejection leaves the target", bounded, 7);
}

static void estimate(void)
{
    struct af_math_pd_line lines[4] = {
        {0, 100, 10 * 65536}, {0, 200, 20 * 65536}, {0x40, 300, 60 * 65536}, {0x8, 0, 1000 * 65536}};
    int mean = -1;
    /* Two clean lines and one asymmetric one; the line with another failure is left out. */
    expect("estimate lines", af_math_pd_estimate(lines, 4, &mean), 3);
    expect("estimate mean", mean, 30);
    lines[1].flags = 0x4;
    mean = -1;
    expect("one clean line establishes nothing", af_math_pd_estimate(lines, 4, &mean), 0);
    expect("no estimate leaves the mean", mean, -1);
    lines[1].flags = 0;
    lines[2].shift_8_8 = 100 + 769;
    expect("a spread over three samples", af_math_pd_estimate(lines, 4, &mean), 0);
    lines[2].shift_8_8 = 30000;
    expect("an out-of-range shift is left out", af_math_pd_estimate(lines, 4, &mean), 2);
    expect("mean without it", mean, 15);
}

static void far_and_scan(void)
{
    int target = 0, start = 0, end = 0;
    expect("within the threshold", af_math_far_target(100, 200, 250, 600, &target), 0);
    expect("beyond the threshold", af_math_far_target(100, 650, 250, 600, &target), 1);
    expect("scaled move", target, 100 + 250 + 400 * 600 / 1000);
    expect("toward the near end", af_math_far_target(100, -650, 250, 600, &target), 1);
    expect("scaled move near", target, 100 - 490);
    expect("scan inside the limit", af_math_clamp_scan(-100, 150, 206, &start, &end), 0);
    expect("scan clamped", af_math_clamp_scan(-100, 400, 206, &start, &end), 1);
    expect("clamped start", start, -100);
    expect("clamped end", end, 206);
    expect("scan collapses", af_math_clamp_scan(300, 400, 206, &start, &end), 0);
    expect("idle scan", af_math_clamp_scan(50, 50, 0, &start, &end), 0);
}

static void tuning(struct af_math_pd_tuning *t)
{
    memset(t, 0, sizeof *t);
    t->valley_peak_hundreds = 1; t->valley_depth_tenths = 30; t->difference_center_32nds = 8;
    t->difference_far_distance = 40; t->difference_near_scale = 16; t->difference_far_scale = 24;
    t->envelope_center_low_32nds = 2; t->envelope_center_high_32nds = 12; t->envelope_distance_low_32nds = 40;
    t->envelope_distance_high_32nds = 20; t->asymmetry_scale_16ths = 16; t->imbalance_center_32nds = 8;
    t->gain_band_low_32nds = 1; t->gain_band_high = 4; t->imbalance_minimum = 10; t->weighted_ratio_scale = 4;
    t->contrast_floor = 10; t->near_center_halves = 4; t->single_valley_center_tenths = 20;
}

static void pd_quality(void)
{
    struct af_math_pd_tuning t;
    struct af_math_pd_minimum first, second, edge;
    struct af_math_pd_thresholds thresholds;
    struct af_math_pd_quality quality;
    static const unsigned int metrics[8] = {2000, 1800, 1900, 1700, 1900, 1700, 1800, 1600};
    unsigned int c1[41], c2[41], i;
    tuning(&t);
    for (i = 0; i < 41; ++i) {
        c1[i] = 100 + 20 * (i - 20) * (i - 20);
        c2[i] = 150 + 22 * (i - 21) * (i - 21);
    }
    c1[19] += 7;
    c2[22] += 5;
    af_math_pd_minimum(c1, 41, 1, &t, &first);
    expect("first valley and index", first.valleys_and_index, 0x140001);
    expect("first shift", first.centered_shift_8_8, 8);
    expect("first contrast", first.contrast, 27);
    expect("first adjusted minimum", first.adjusted_minimum, 100);
    expect("first edge", first.interpolation_edge, 0);
    af_math_pd_minimum(c2, 41, 1, &t, &second);
    expect("second valley and index", second.valleys_and_index, 0x150001);
    expect("second shift", second.centered_shift_8_8, 251);
    af_math_pd_minimum(c1, 40, 1, &t, &edge);
    expect("short curve is an edge", edge.interpolation_edge, 1);
    expect("short curve reads nothing", edge.contrast, 0);

    memset(&thresholds, 0, sizeof thresholds);
    thresholds.maximum_response_imbalance_percent = 80;
    thresholds.maximum_metric_percent = 100;
    thresholds.maximum_group_distance_8_8 = 0xffff;
    thresholds.check_response_ratios = 1;
    thresholds.minimum_ratio_check_contrast = 128;
    thresholds.maximum_response_ratio_difference_8_8 = 1024;
    thresholds.minimum_contrast = 128;
    thresholds.minimum_ceiling_scale_2_11 = 16000;
    thresholds.compare_shifted_curves = 1;
    thresholds.maximum_curve_difference_ratio_8_8 = 256;
    thresholds.curve_window_radius = 3;
    thresholds.minimum_curve_difference_contrast = 128;
    thresholds.check_curve_slope_ratios = 1;
    thresholds.maximum_near_slope_ratio_8_8 = 128;
    thresholds.maximum_far_slope_ratio_8_8 = 128;
    thresholds.minimum_slope_check_contrast = 128;
    thresholds.check_contrast_asymmetry = 1;
    thresholds.contrast_asymmetry_limit = 1000;
    memset(&quality, 0, sizeof quality);
    memcpy(quality.metrics, metrics, sizeof metrics);
    quality.first_minimum = first;
    quality.second_minimum = second;
    quality.scaled_contrast = 20;
    expect("valid line", af_math_pd_quality(&thresholds, c1, c2, 1, 41, &t, &quality), AF_MATH_PD_VALID);
    expect("valid flags", quality.validity_flags, 0);
    expect("ceiling", quality.minimum_ceiling, 210);
    expect("curve difference", quality.curve_difference_ratio_8_8, 27);
    expect("difference sum", quality.curve_difference_sum, 5);
    expect("total sum", quality.curve_total_sum, 46);
    expect("asymmetry", quality.contrast_asymmetry_1_7, 237);

    quality.metrics[0] = quality.metrics[1] = 0;
    quality.validity_flags = 0;
    expect("no response", af_math_pd_quality(&thresholds, c1, c2, 1, 41, &t, &quality), AF_MATH_PD_FAILED);
    expect("no response flag", quality.validity_flags, AF_MATH_PD_RESPONSE_IMBALANCE);
    thresholds.minimum_ceiling_scale_2_11 = 2048;
    quality.validity_flags = 0;
    af_math_pd_quality(&thresholds, c1, c2, 1, 41, &t, &quality);
    expect("low ceiling", quality.validity_flags, AF_MATH_PD_RESPONSE_IMBALANCE | AF_MATH_PD_MINIMUM_CEILING);
    quality.validity_flags = 0;
    expect("short curve fails", af_math_pd_quality(&thresholds, c1, c2, 1, 40, &t, &quality), AF_MATH_PD_FAILED);
    expect("short curve flag", quality.validity_flags, AF_MATH_PD_LOW_CONTRAST);
}

static void accumulate(void)
{
    unsigned int sums[3] = {10, 20, 30}, values[3] = {1, 2, 3};
    expect("sum of costs", af_math_accumulate(sums, values, 3, 1), 1);
    expect("sum", sums[2], 33);
    expect("value is the sum", values[2], 33);
    expect("sum of metrics", af_math_accumulate(sums, values, 3, 2), 1);
    expect("sum again", sums[0], 22);
    expect("value is the mean", values[0], 11);
    values[1] = AF_MATH_SUM_LIMIT;
    expect("a sum beyond the limit", af_math_accumulate(sums, values, 3, 1), 0);
    expect("the ones before it are added", sums[0], 33);
    expect("it is not", sums[1], 44);
    expect("nor the ones after", sums[2], 66);
}

int main(void)
{
    bound();
    estimate();
    far_and_scan();
    pd_quality();
    accumulate();
    if (failures) return 1;
    puts("af-math: ok");
    return 0;
}
