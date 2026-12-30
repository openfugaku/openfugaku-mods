/* The phase minimum and line quality (include/af_math.h), with the X-E2 4.11 / X-T1 5.52 results.
 *
 * A line is two 41-point correlation curves. af_math_pd_minimum places each curve's minimum between samples;
 * af_math_pd_quality then runs one test per failure flag. The tests are independent but for two rules: a line
 * whose curves each have one valley, far from the center, skips the shape tests, and a line that fails the
 * shifted-curve test skips the distance envelope.
 *
 * Counters wrap as the cameras' 32-bit words do, so differences are taken unsigned and read back signed. */
#include "include/af_math.h"

#define POINTS 41u
#define CENTER (POINTS / 2u)

static int magnitude(unsigned int difference)
{
    return (int)((int)difference < 0 ? 0u - difference : difference);
}

static int at_least_one(int value) { return value < 1 ? 1 : value; }

static int falls(unsigned int from, unsigned int to) { return (int)(from - to) > 0; }

static unsigned int lowest(const unsigned int *curve)
{
    unsigned int i, best = 0;
    for (i = 1; i < POINTS; ++i)
        if (curve[i] < curve[best]) best = i;
    return best;
}

/* The minimum */

/* A valley falls through two samples on each side. */
static int is_valley(const unsigned int *p)
{
    return falls(p[-2], p[-1]) && falls(p[-1], p[0]) && falls(p[1], p[0]) && falls(p[2], p[1]);
}

/* The deep valley nearest the center, or the lowest sample when no valley is deep enough. *valleys counts every
 * valley, deep or not. */
static unsigned int central_valley(const unsigned int *curve, const struct af_math_pd_tuning *tuning,
                                   unsigned int *valleys)
{
    const unsigned int bottom = lowest(curve);
    unsigned int i, peak = 0, best = bottom;
    int nearest = POINTS;

    for (i = 0; i < POINTS; ++i)
        if (curve[i] > peak) peak = curve[i];
    if (peak < tuning->valley_peak_hundreds * 100u) return bottom;
    for (i = 2; i < POINTS - 2; ++i) {
        const int distance = magnitude(i - CENTER);
        if (!is_valley(&curve[i])) continue;
        ++*valleys;
        if (curve[i] * 10u < curve[bottom] * tuning->valley_depth_tenths && distance < nearest) {
            nearest = distance;
            best = i;
        }
    }
    return best;
}

/* The minimum's offset from the lowest sample, in 1/256 sample, where the smoothed slope of the five samples
 * around it crosses zero. Returns 0 on a flat or straight run. */
static int slope_crossing(const unsigned int *p, short *offset)
{
    const long long slope = 3 * ((long long)p[2] - p[-2]) + 4 * ((long long)p[1] - p[-1]);
    const long long curvature = 5 * ((long long)p[-2] + p[2] - 2 * (long long)p[0]);

    if (!slope || !curvature) return 0;
    *offset = (short)(-256 * slope / curvature);
    return 1;
}

/* The same where the two sides, taken as straight lines, meet. The side with the lower neighbor gives the second
 * point of its line; without that sample the minimum is at the curve's edge. */
static int sides_meet(const unsigned int *curve, unsigned int at, short *offset)
{
    const long long left = curve[at - 1], right = curve[at + 1], bottom = curve[at];
    long long steepness;

    if (left < right) {
        if (at < 2) return 0;
        steepness = curve[at - 2] - left + right - bottom;
    } else {
        if (at + 2 >= POINTS) return 0;
        steepness = curve[at + 2] - right + left - bottom;
    }
    if (steepness) *offset = (short)((left - right) * 256 / steepness);
    return 1;
}

void af_math_pd_minimum(const unsigned int *curve, unsigned int count, int prefer_central_valley,
                        const struct af_math_pd_tuning *tuning, struct af_math_pd_minimum *result)
{
    static const struct af_math_pd_minimum none = {0, 0, 0, 0, 1};
    unsigned int at, shoulder, valleys = 0, tilt = 0;
    short offset = 0;
    int edge = 0;

    if (!result) return;
    if (!curve || count != POINTS) {
        *result = none;
        return;
    }
    at = prefer_central_valley == 1 ? central_valley(curve, tuning, &valleys) : lowest(curve);
    if (at == 0 || at == POINTS - 1) {
        shoulder = curve[at ? at - 1 : 1];
        edge = 1;
    } else {
        const unsigned int left = curve[at - 1], right = curve[at + 1];
        shoulder = left > right ? left : right;
        /* One valley is smooth enough for five samples, where the curve has them. */
        if (valleys != 1 || at < 2 || at + 2 >= POINTS || !slope_crossing(&curve[at], &offset)) {
            tilt = shoulder - (left > right ? right : left);
            edge = !sides_meet(curve, at, &offset);
        }
    }
    result->valleys_and_index = (int)(valleys | at << 16);
    result->centered_shift_8_8 = (short)(offset + ((int)at - (int)CENTER) * 256);
    result->contrast = shoulder - curve[at];
    result->adjusted_minimum = (int)(curve[at] - (unsigned int)((int)tilt / 2));
    result->interpolation_edge = (unsigned int)edge;
}

/* The quality tests */

struct line {
    const struct af_math_pd_thresholds *limits;
    const struct af_math_pd_tuning *tuning;
    struct af_math_pd_quality *quality;
    int center_error;       /* how far the first minimum lies from its nominal place, 8.8 */
    int separation;         /* between the two minima, 8.8, by the combine mode */
    int distance;           /* the separation's difference from the nominal one, at least 1 */
};

static int valley_count(const struct af_math_pd_minimum *minimum) { return (short)minimum->valleys_and_index; }

static int separation(int combine_mode, int first, int second)
{
    if (combine_mode == 1) return magnitude((unsigned int)first - (unsigned int)second);
    if (combine_mode == 2) return magnitude((unsigned int)second * 2u);
    return 0;
}

static int responses_unbalanced(const struct line *line)
{
    const unsigned int first = line->quality->metrics[0], second = line->quality->metrics[1];
    const unsigned int high = first > second ? first : second, low = first > second ? second : first;

    if (!high) return 1;
    line->quality->response_imbalance_limit_percent = line->limits->maximum_response_imbalance_percent;
    return (unsigned long long)(high - low) * 100 / high >= line->limits->maximum_response_imbalance_percent;
}

/* No valley and a curve flatter than the floor fail anywhere; a merely weak one only near the center, and not
 * when it has exactly one valley. */
static int contrast_too_low(const struct line *line)
{
    const struct af_math_pd_minimum *first = &line->quality->first_minimum;
    const int valleys = valley_count(first);

    line->quality->minimum_contrast = line->limits->minimum_contrast;
    if (!valleys || first->contrast < line->tuning->contrast_floor) return 1;
    return valleys != 1 && first->contrast <= line->limits->minimum_contrast &&
        line->center_error < line->tuning->near_center_halves * 128;
}

/* The curve's floor may reach only a share of its contrast. */
static int floor_too_high(const struct line *line)
{
    const struct af_math_pd_minimum *first = &line->quality->first_minimum;
    const long long share = line->limits->minimum_ceiling_scale_2_11;

    line->quality->minimum_ceiling = share ? (int)(share * first->contrast / 2048) : 0x7fffffff;
    return line->quality->minimum_ceiling <= first->adjusted_minimum;
}

/* A minimum's contrast over its floor, 8.8. */
static int gain(const struct af_math_pd_minimum *minimum)
{
    const unsigned int level = (unsigned int)magnitude((unsigned int)minimum->adjusted_minimum);
    return (int)(minimum->contrast * 256u / (level ? level : 1u));
}

/* Near the center, in a band of gain, a response imbalance counts by the distance it comes with. */
static int imbalance_outweighs_gain(const struct line *line)
{
    const struct af_math_pd_tuning *tuning = line->tuning;
    const long long first = line->quality->metrics[0], second = line->quality->metrics[1];
    const int imbalance = magnitude((unsigned int)((first - second) * 1024 / (first + second)));
    int first_gain, second_gain, spread, lower;

    if (imbalance < tuning->imbalance_minimum || line->center_error >= tuning->imbalance_center_32nds * 8)
        return 0;
    first_gain = gain(&line->quality->first_minimum);
    second_gain = gain(&line->quality->second_minimum);
    spread = at_least_one(magnitude((unsigned int)first_gain - (unsigned int)second_gain));
    lower = at_least_one(first_gain < second_gain ? first_gain : second_gain);
    if (lower > tuning->gain_band_high * 256 || lower <= tuning->gain_band_low_32nds * 8) return 0;
    return (unsigned long long)((long long)(int)(imbalance * 256u) * (int)(line->distance * 256u) /
                                ((long long)spread * lower)) >
        (unsigned long long)line->limits->maximum_response_ratio_difference_8_8 * tuning->weighted_ratio_scale;
}

static int response_ratios_differ(const struct line *line)
{
    const unsigned int *metrics = line->quality->metrics;
    int first, second;

    if (!line->limits->check_response_ratios || !metrics[1] || !metrics[5] ||
        line->quality->first_minimum.contrast < line->limits->minimum_ratio_check_contrast)
        return 0;
    first = (int)((long long)metrics[0] * 256 / (int)metrics[1]);
    second = (int)((long long)metrics[4] * 256 / (int)metrics[5]);
    line->quality->response_ratio_difference_8_8 =
        (unsigned int)magnitude((unsigned int)first - (unsigned int)second);
    return line->quality->response_ratio_difference_8_8 >= line->limits->maximum_response_ratio_difference_8_8 ||
        imbalance_outweighs_gain(line);
}

/* The curves laid over each other at the nominal offset, in a window around the second minimum: the sum of their
 * differences over the sum of their values, 8.8. Returns 0 when a window that is not empty leaves a curve; an
 * empty one compares nothing. */
static int compare_shifted(const struct line *line, const unsigned int *first, const unsigned int *second)
{
    struct af_math_pd_quality *quality = line->quality;
    const int offset = line->limits->nominal_offset_samples, radius = (int)line->limits->curve_window_radius;
    const int middle = (int)((unsigned int)quality->second_minimum.valleys_and_index >> 16);
    const int last = (int)POINTS - 1 - offset;
    int from = middle - radius, to = middle + radius, i, inside;
    unsigned int differences = 0, values = 0;

    if (from < 0) from = 0;
    if (to > last) to = last;
    inside = to < (int)POINTS && to + offset < (int)POINTS;
    for (i = from; inside && i <= to; ++i) {
        const unsigned int a = first[i], b = second[i + offset];
        differences += (a > b ? a - b : b - a) >> 6;
        values += (a + b) >> 6;
    }
    quality->curve_difference_ratio_8_8 = values ? differences * 256u / values : 0;
    quality->curve_difference_limit_8_8 = line->limits->maximum_curve_difference_ratio_8_8;
    quality->curve_difference_sum = differences;
    quality->curve_total_sum = values;
    return inside || to < from;
}

static int shifted_curves_differ(const struct line *line)
{
    const struct af_math_pd_tuning *tuning = line->tuning;
    const unsigned int scale = line->distance > tuning->difference_far_distance ? tuning->difference_far_scale :
        tuning->difference_near_scale;

    return line->quality->first_minimum.contrast > line->limits->minimum_curve_difference_contrast &&
        line->center_error <= tuning->difference_center_32nds * 8 &&
        line->quality->curve_difference_ratio_8_8 >
            line->limits->maximum_curve_difference_ratio_8_8 * scale >> 4;
}

/* The distance allowed at the line's center error: level up to one bound and past another, a straight line
 * between them. */
static int distance_outside_envelope(const struct line *line)
{
    const struct af_math_pd_tuning *tuning = line->tuning;
    const int near = tuning->envelope_center_low_32nds, far = tuning->envelope_center_high_32nds;
    const int at_near = tuning->envelope_distance_low_32nds, at_far = tuning->envelope_distance_high_32nds;
    unsigned int allowed;

    if (line->center_error <= near * 8) allowed = (unsigned int)at_near * 8u;
    else if (line->center_error > far * 8) allowed = (unsigned int)at_far * 8u;
    /* The cameras divide unsigned: an envelope that narrows outward allows any distance between the bounds. */
    else allowed = (unsigned int)((at_far - at_near) * (line->center_error - near * 8)) / (unsigned int)(far - near) +
        (unsigned int)at_near * 8u;
    return (unsigned int)line->distance > allowed;
}

/* One shoulder of the first curve, going `step` (-1 or 1) from its lowest sample: it must rise at each of three
 * steps, and each rise must be steep enough against the one before it. Samples the curve does not have pass. */
static int shoulder_holds(const struct line *line, const unsigned int *curve, int at, int step,
                          unsigned int *near_ratio, unsigned int *far_ratio)
{
    const int room = step < 0 ? at : (int)POINTS - 1 - at;
    const unsigned int *p = &curve[at];
    unsigned long long ratio;

    if (room < 2) return 1;
    if (p[2 * step] <= p[step]) return 0;
    if (p[step] > p[0]) {
        ratio = (unsigned long long)(p[2 * step] - p[step]) * 256 / (p[step] - p[0]);
        *near_ratio = (unsigned int)ratio;
        if (ratio <= line->limits->maximum_near_slope_ratio_8_8) return 0;
    }
    if (room < 3) return 1;
    if (p[3 * step] <= p[2 * step]) return 0;
    ratio = (unsigned long long)(p[3 * step] - p[2 * step]) * 256 / (p[2 * step] - p[step]);
    *far_ratio = (unsigned int)ratio;
    return ratio > line->limits->maximum_far_slope_ratio_8_8;
}

static int shoulders_misshapen(const struct line *line, const unsigned int *curve)
{
    struct af_math_pd_quality *quality = line->quality;
    const int at = (int)lowest(curve);

    if (!line->limits->check_curve_slope_ratios) return 0;
    quality->minimum_slope_check_contrast = line->limits->minimum_slope_check_contrast;
    if (quality->first_minimum.contrast < quality->minimum_slope_check_contrast) return 0;
    quality->left_near_slope_ratio_8_8 = quality->left_far_slope_ratio_8_8 = 0;
    quality->right_near_slope_ratio_8_8 = quality->right_far_slope_ratio_8_8 = 0;
    return !shoulder_holds(line, curve, at, -1, &quality->left_near_slope_ratio_8_8,
                           &quality->left_far_slope_ratio_8_8) ||
        !shoulder_holds(line, curve, at, 1, &quality->right_near_slope_ratio_8_8,
                        &quality->right_far_slope_ratio_8_8);
}

/* The two floors' difference over the mean contrast (1.7), weighted by the distance. The products are the
 * cameras' 16-bit ones. */
static int floors_differ(const struct line *line)
{
    struct af_math_pd_quality *quality = line->quality;
    const struct af_math_pd_minimum *first = &quality->first_minimum, *second = &quality->second_minimum;
    const unsigned int difference = (unsigned int)magnitude((unsigned int)first->adjusted_minimum -
                                                            (unsigned int)second->adjusted_minimum);
    const unsigned int contrast = (first->contrast + second->contrast) >> 1;
    const unsigned int limit = line->limits->contrast_asymmetry_limit;
    unsigned short weighted, allowed;

    quality->contrast_asymmetry_1_7 = (unsigned short)(difference * 128u / (contrast ? contrast : 1u));
    quality->contrast_asymmetry_limit = (unsigned short)limit;
    weighted = (unsigned short)((int)((line->distance & 0xffffu) * quality->contrast_asymmetry_1_7) / 10);
    allowed = (unsigned short)(line->tuning->asymmetry_scale_16ths * limit * 10u / 16u);
    return line->limits->check_contrast_asymmetry == 1 && weighted > allowed;
}

int af_math_pd_quality(const struct af_math_pd_thresholds *thresholds, const unsigned int *first_curve,
                       const unsigned int *second_curve, int combine_mode, int sample_count,
                       const struct af_math_pd_tuning *tuning, struct af_math_pd_quality *quality)
{
    struct line line = {thresholds, tuning, quality, 0, 0, 0};
    unsigned int failed = 0;
    int one_valley_each, nominal;

    if (!quality) return AF_MATH_PD_FAILED;
    if (!thresholds || !first_curve || !second_curve || sample_count != (int)POINTS) {
        quality->validity_flags |= AF_MATH_PD_LOW_CONTRAST;
        return AF_MATH_PD_FAILED;
    }
    nominal = thresholds->nominal_offset_samples;
    line.center_error = magnitude((unsigned int)quality->first_minimum.centered_shift_8_8 + nominal * 128u);
    line.separation = separation(combine_mode, quality->first_minimum.centered_shift_8_8,
                                 quality->second_minimum.centered_shift_8_8);
    line.distance = at_least_one(magnitude((unsigned int)line.separation - nominal * 256u));
    one_valley_each = valley_count(&quality->first_minimum) == 1 && valley_count(&quality->second_minimum) == 1 &&
        line.center_error > tuning->single_valley_center_tenths * 10;

    if (responses_unbalanced(&line)) failed |= AF_MATH_PD_RESPONSE_IMBALANCE;
    quality->metric_limit_percent = thresholds->maximum_metric_percent;
    if (quality->scaled_contrast >= quality->metric_limit_percent) failed |= AF_MATH_PD_METRIC_LIMIT;
    if (line.separation >= thresholds->maximum_group_distance_8_8) failed |= AF_MATH_PD_GROUP_SHIFT;
    if (contrast_too_low(&line)) failed |= AF_MATH_PD_LOW_CONTRAST;
    if (floor_too_high(&line)) failed |= AF_MATH_PD_MINIMUM_CEILING;
    if (response_ratios_differ(&line)) failed |= AF_MATH_PD_RESPONSE_RATIO;
    if (combine_mode == 1 && thresholds->compare_shifted_curves == 1 && !one_valley_each &&
        nominal >= 0 && nominal < (int)POINTS) {
        if (!compare_shifted(&line, first_curve, second_curve)) failed |= AF_MATH_PD_LOW_CONTRAST;
        if (shifted_curves_differ(&line) || distance_outside_envelope(&line)) failed |= AF_MATH_PD_ASYMMETRY;
    }
    if (shoulders_misshapen(&line, first_curve)) failed |= AF_MATH_PD_SLOPE_RATIO;
    if (!one_valley_each && floors_differ(&line)) failed |= AF_MATH_PD_ASYMMETRY;
    quality->validity_flags |= failed;
    return quality->validity_flags ? AF_MATH_PD_FAILED : AF_MATH_PD_VALID;
}
