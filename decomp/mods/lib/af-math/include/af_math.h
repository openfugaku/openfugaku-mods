#ifndef AF_MATH_H
#define AF_MATH_H
/* AF calculations over explicit inputs. Positions and targets are in the lens's own focus units, as the caller
 * reads them; phase shifts are 8.8 correlation samples and defocus is 16.16 focus units. Nothing here reads a
 * camera, a configuration bank or storage of its own: the caller passes every value and owns every result. */

/* af_math_bound_target's answer. */
enum { AF_MATH_TARGET_IN_RANGE, AF_MATH_TARGET_CLAMPED, AF_MATH_TARGET_REJECTED };

/* Bound a drive target to the focus limits [lower, upper]. The limits are in the frame a target reaches by adding
 * `offset`: the target is moved into it, clamped there and moved back. *bounded receives the target to drive,
 * the target itself when it is in range. A target outside the signed 16-bit range, or inverted limits, is
 * rejected and leaves *bounded alone. */
int af_math_bound_target(int target, int lower, int upper, int offset, int *bounded);

/* One correlation line of a phase measurement. */
struct af_math_pd_line {
    unsigned int flags;         /* the line's failure flags: 0 for a clean line */
    int shift_8_8;              /* phase shift */
    int defocus_16_16;          /* the defocus the shift converts to */
};

/* The lines failure flags that may still take part in an estimate (low contrast, asymmetry). */
#define AF_MATH_PD_ESTIMATE_FLAGS 0x44u

/* An estimate from a measurement whose lines failed: the mean defocus, in whole focus units, of the lines with
 * only AF_MATH_PD_ESTIMATE_FLAGS set and a shift inside +/-30000. It needs two such lines, two of them clean, and
 * their shifts at most three samples apart. Returns the number of lines used, 0 when there is no estimate (and
 * *mean_defocus is left alone). */
unsigned int af_math_pd_estimate(const struct af_math_pd_line *lines, unsigned int count, int *mean_defocus);

/* The large-defocus correction of a phase drive from `origin` that a measurement put `error` away: the part of
 * the move beyond `threshold` is scaled by gain_permille / 1000. Returns 0 when the move is within the threshold;
 * otherwise 1 and the corrected target in *target. */
int af_math_far_target(int origin, int error, int threshold, int gain_permille, int *target);

/* A contrast scan's ends clamped so neither is nearer than `limit` (nearer is larger). Returns 1 when the clamped
 * scan should replace the scan: something changed, and the scan neither collapses nor reverses. */
int af_math_clamp_scan(int start, int end, int limit, int *bounded_start, int *bounded_end);

/* The most a sum of af_math_accumulate may reach. */
#define AF_MATH_SUM_LIMIT 0x1fffffffU

/* Add `values` to the running `sums` and replace each value by its sum divided by `divisor` (1 or more). Returns 0
 * when a value or a sum would pass AF_MATH_SUM_LIMIT; the ones before it have been added by then. */
int af_math_accumulate(unsigned int *sums, unsigned int *values, unsigned int count, unsigned int divisor);

/* The X-E2 4.11 / X-T1 5.52 phase minimum and line quality. Only 41-point curves are supported. */

/* A curve's interpolated minimum. The first word is the minimum's valley count (low 16 bits) and its sample index
 * (high 16 bits), not a fractional shift. */
struct af_math_pd_minimum {
    int valleys_and_index;
    int centered_shift_8_8;
    unsigned int contrast;
    int adjusted_minimum;
    unsigned int interpolation_edge;
};

/* A line's quality thresholds, as the phase correlation passes them. */
struct af_math_pd_thresholds {
    unsigned int maximum_response_imbalance_percent, maximum_metric_percent;
    unsigned short maximum_group_distance_8_8, reserved_0a;
    unsigned int check_response_ratios, minimum_ratio_check_contrast;
    unsigned int maximum_response_ratio_difference_8_8, minimum_contrast;
    short minimum_ceiling_scale_2_11, reserved_1e;
    unsigned int compare_shifted_curves, maximum_curve_difference_ratio_8_8;
    unsigned int curve_window_radius, minimum_curve_difference_contrast;
    int nominal_offset_samples;
    unsigned int check_curve_slope_ratios, maximum_near_slope_ratio_8_8;
    unsigned int maximum_far_slope_ratio_8_8, minimum_slope_check_contrast;
    unsigned int check_contrast_asymmetry;
    unsigned short contrast_asymmetry_limit, reserved_4a;
    unsigned int reserved_4c[4];
};

/* A line's quality summary: the caller fills metrics, both minima and scaled_contrast; af_math_pd_quality adds
 * the rest and the failure flags. */
struct af_math_pd_quality {
    unsigned int metrics[8];
    struct af_math_pd_minimum first_minimum, second_minimum;
    unsigned int minimum_contrast;
    int minimum_ceiling;
    unsigned int curve_difference_ratio_8_8, curve_difference_limit_8_8;
    unsigned int curve_difference_sum, curve_total_sum, minimum_slope_check_contrast;
    unsigned int left_far_slope_ratio_8_8, left_near_slope_ratio_8_8;
    unsigned int right_near_slope_ratio_8_8, right_far_slope_ratio_8_8;
    unsigned short contrast_asymmetry_1_7, contrast_asymmetry_limit;
    unsigned int response_imbalance_limit_percent, metric_limit_percent;
    unsigned int scaled_contrast, validity_flags;
    unsigned int response_ratio_difference_8_8;
    int phase_shift_8_8, defocus_16_16;
};

/* Line failure flags af_math_pd_quality sets. */
enum {
    AF_MATH_PD_RESPONSE_IMBALANCE = 1, AF_MATH_PD_METRIC_LIMIT = 2, AF_MATH_PD_LOW_CONTRAST = 4,
    AF_MATH_PD_MINIMUM_CEILING = 8, AF_MATH_PD_SLOPE_RATIO = 0x10, AF_MATH_PD_RESPONSE_RATIO = 0x20,
    AF_MATH_PD_ASYMMETRY = 0x40, AF_MATH_PD_GROUP_SHIFT = 0x80
};
/* af_math_pd_quality's answer. */
enum { AF_MATH_PD_VALID = 0, AF_MATH_PD_FAILED = 2 };

/* The X-E2/X-T1 tuning the minimum and quality read, one byte each. The comments name the configuration bytes the
 * values come from on those bodies. */
struct af_math_pd_tuning {
    unsigned char valley_peak_hundreds;         /* e0ad: a curve maximum of at least 100 times this looks for valleys */
    unsigned char valley_depth_tenths;          /* e0ae: a valley below this many tenths of the minimum is accepted */
    unsigned char difference_center_32nds;      /* e827: shifted curves are compared this near the center */
    unsigned char difference_far_distance;      /* e828: a group distance above this takes the far scale */
    unsigned char difference_near_scale;        /* e829: the curve difference limit's scale, 16ths */
    unsigned char difference_far_scale;         /* e82a */
    unsigned char envelope_center_low_32nds;    /* e82b: the distance envelope's center bounds */
    unsigned char envelope_center_high_32nds;   /* e82c */
    unsigned char envelope_distance_low_32nds;  /* e82d: and its allowed distances there */
    unsigned char envelope_distance_high_32nds; /* e82e */
    unsigned char asymmetry_scale_16ths;        /* e830 */
    unsigned char imbalance_center_32nds;       /* e831: the weighted response test applies this near the center */
    unsigned char gain_band_low_32nds;          /* e832: and in this band of minimum gain */
    unsigned char gain_band_high;               /* e833 */
    unsigned char imbalance_minimum;            /* e834: from this normalized imbalance */
    unsigned char weighted_ratio_scale;         /* e835 */
    unsigned char contrast_floor;               /* e836: a first minimum below this contrast fails */
    unsigned char near_center_halves;           /* e837: weak contrast fails this near the center */
    unsigned char single_valley_center_tenths;  /* e838: one valley each beyond this bypasses the shape tests */
};

/* The minimum of a 41-point curve. With prefer_central_valley 1, a strict valley nearest the center wins over the
 * global minimum. Any other count gives an edge minimum without reading the curve. */
void af_math_pd_minimum(const unsigned int *curve, unsigned int count, int prefer_central_valley,
                        const struct af_math_pd_tuning *tuning, struct af_math_pd_minimum *result);

/* A line's quality from its two curves and the summary's minima: sets the failure flags and returns
 * AF_MATH_PD_VALID or AF_MATH_PD_FAILED. A malformed request fails as low contrast. */
int af_math_pd_quality(const struct af_math_pd_thresholds *thresholds, const unsigned int *first_curve,
                       const unsigned int *second_curve, int combine_mode, int sample_count,
                       const struct af_math_pd_tuning *tuning, struct af_math_pd_quality *quality);

/* The X-T2's and X-H1's choice among the points of a zone. Sorts the positions from the largest down, takes the first
 * run of `need` neighbours that lie within `tolerance`, then every further position within `tolerance` of the run's
 * first. Returns the size of that group and its rounded mean in *mean, or 0 when no run agrees. */
int af_math_zone_group(short *positions, int count, int tolerance, int need, int *mean);

typedef char af_math_pd_minimum_size[sizeof(struct af_math_pd_minimum) == 20 ? 1 : -1];
typedef char af_math_pd_thresholds_size[sizeof(struct af_math_pd_thresholds) == 0x5c ? 1 : -1];
typedef char af_math_pd_quality_size[sizeof(struct af_math_pd_quality) == 148 ? 1 : -1];
#endif
