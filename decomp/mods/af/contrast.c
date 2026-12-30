/* Contrast AF over the scan the body runs. No lens commands or motor policy. */
#include "af.h"
#include "fm_focus_af.h"
#include "fm_focus_scan.h"

#define AF_CONTRAST_CAPACITY 252
/* Outside the signed 16-bit lens-position domain; diagnostic sentinel only. */
#define AF_CONTRAST_NO_POSITION (-32769)
/* Regenerate: round(65535 * (clamp(2*bin-16, 0, 219)/219)**2.2).
 * Histogram bins are Y/2; use the calibrated gamma, not encoded luma. */
static const unsigned short linear_brightness[128] = {
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 2, 10, 24, 45, 74, 110, 155,
    207, 269, 339, 418, 506, 603, 710, 826,
    952, 1088, 1234, 1390, 1556, 1732, 1919, 2116,
    2324, 2542, 2771, 3011, 3262, 3524, 3797, 4081,
    4376, 4683, 5001, 5330, 5671, 6023, 6387, 6762,
    7150, 7549, 7960, 8383, 8818, 9265, 9724, 10195,
    10678, 11174, 11681, 12202, 12734, 13279, 13837, 14407,
    14989, 15584, 16192, 16813, 17446, 18092, 18751, 19423,
    20108, 20805, 21516, 22240, 22976, 23726, 24489, 25266,
    26055, 26858, 27674, 28503, 29346, 30202, 31072, 31955,
    32852, 33762, 34686, 35623, 36574, 37539, 38518, 39510,
    40516, 41536, 42569, 43617, 44678, 45754, 46843, 47946,
    49064, 50195, 51340, 52500, 53674, 54862, 56064, 57280,
    58511, 59756, 61015, 62288, 63576, 64878, 65535, 65535,
    65535, 65535, 65535, 65535, 65535, 65535, 65535, 65535
};
struct af_contrast_sample { int position; unsigned int value, smooth; };
FM_NATIVE_SETTINGS_SHARED struct {
    int active, count, best, drops, confirmed, fitted, fit_position;
    int prior, prior_valid;
    unsigned int reference_brightness, noise, rejected_cells;
    unsigned int plans, samples, stops, fits, bounded;
    struct af_contrast_sample points[AF_CONTRAST_CAPACITY];
} af_contrast;

FM_NATIVE_SETTINGS_SHARED struct { int valid, position; } af_contrast_candidate;
static int af_contrast_scan_bounded;
FM_NATIVE_SETTINGS_SHARED struct { int valid, position, conversion, direction, restored; } af_contrast_pd;

/* Read-only benchmark diagnostics for the asynchronous stock calculation.
 * Keep the sample ABI independent of this bounded callback ledger. */
FM_NATIVE_SETTINGS_SHARED struct {
    unsigned int posts, intercepted, callbacks, rewritten, invalid_index;
    struct {
        int active, fitted;
        unsigned int status, point_index;
        int original_position, applied_position;
    } records[8];
} af_contrast_callbacks;

static int abs_int(int value) { return value < 0 ? -value : value; }
static int clamp_int(int value, int low, int high)
{ return value < low ? low : value > high ? high : value; }

/* Historical scene-fitted metric: explicit experimental switch only. */
static int dark_mixed_search(void)
{
    return af_effective.contrast_search && af_effective.contrast_processing &&
        af_effective.contrast_dark_mix && !af_effective.contrast_plane &&
        af_contrast.reference_brightness;
}
static int search_window(void)
{ return dark_mixed_search() ? 1 : af_effective.contrast_window; }
static int fit_samples(void)
{ return dark_mixed_search() ? 5 : af_effective.peak_fit_samples; }

static void scan_reset(void)
{
    af_contrast_pd.valid = af_contrast_pd.restored = 0;
    /* Parent start runs for both direct contrast and the PDAF child. The
     * PDAF result hook alone cannot clear a previous contrast-only press. */
    af_contrast.active = 0;
    af_contrast.prior_valid = 0;
    af_contrast_candidate.valid = 0;
    af_contrast_scan_bounded = 0;
}
FM_ON(FM_FocusScanReset, scan_reset);

void af_contrast_decision(void)
{
    int group, line, votes, low, high, index;
    long long defocus_sum;
    struct af_math_pd_line lines[FM_FOCUS_AF_LINES];
    struct FM_FocusAfMeasurement m;
    FM_FocusAf_measurement(&m);
    af_contrast.active = 0;
    af_contrast.prior_valid = 0;
    af_contrast_candidate.valid = 0;
    af_contrast_scan_bounded = 0;
    /* A3: retain state-zero PD for this parent press, even if fb1c has
     * changed the hybrid outcome or a later PD measurement fails. */
    if (af_effective.pd_target_protection && m.count &&
        m.quality == FM_FOCUS_AF_VALID) {
        af_contrast_pd.valid = 1;
        af_contrast_pd.position = m.target;
        af_contrast_pd.conversion = m.target_frame;
        af_contrast_pd.direction = m.frame;
    }
    if (!af_effective.contrast_search ||
        m.outcome != FM_FOCUS_AF_SCAN ||
        m.quality < FM_FOCUS_AF_FAILED ||
        !m.count || !m.has_lines) return;
    index = m.count - 1;
    if (index > 2) index = 2;
    /* Only a direction/range prior. Failed low-signal/response/motion lines
     * are not evidence. Require three agreeing, non-edge shifts in one group. */
    for (group = 1; group >= 0; --group) {
        if (!FM_FocusAf_lines(index, group, lines)) continue;
        votes = 0; defocus_sum = 0; low = 100000; high = -100000;
        for (line = 0; line < FM_FOCUS_AF_LINES; ++line) {
            int shift = lines[line].shift_8_8;
            if ((lines[line].flags & ~0x40U) ||
                abs_int(shift) < af_effective.contrast_prior_min_shift ||
                abs_int(shift) > af_effective.contrast_prior_max_shift) continue;
            if (shift < low) low = shift;
            if (shift > high) high = shift;
            defocus_sum += lines[line].defocus_16_16; ++votes;
        }
        if (votes < af_effective.contrast_prior_lines || (low < 0 && high > 0) ||
            high - low > af_effective.contrast_prior_spread) continue;
        /* Stock has already converted every line to signed 16.16 defocus
         * using its lens-dependent calibration. Its sign is opposite
         * phase shift. Use that relative displacement, not an assumed scale
         * or sign; broad bounds below still do not accept a failed PD lock. */
        af_contrast.prior = m.position
                              + (int)(defocus_sum / ((long long)votes * 65536));
        af_contrast.prior_valid = 1;
        return;
    }
}

void af_contrast_prepare(void)
{
    struct FM_FocusScanPlan plan;
    struct FM_FocusAfMeasurement m;
    int low, high, center, radius, position, ascending;
    FM_FocusScan_plan(&plan);
    ++af_contrast.plans;
    af_contrast_scan_bounded = 0;
    af_contrast.active = !plan.idle;
    /* A terminal no-plan response must not erase the completed scan's
     * diagnostics or fitted target before the press result is read. */
    if (!af_contrast.active) return;
    af_contrast.count = af_contrast.drops = af_contrast.confirmed = af_contrast.fitted = 0;
    af_contrast.best = -1;
    af_contrast.reference_brightness = af_contrast.noise = 0;
    if (!af_effective.contrast_search) return;
    low = plan.start < plan.end ? plan.start : plan.end;
    high = plan.start < plan.end ? plan.end : plan.start;
    FM_FocusAf_measurement(&m);
    position = m.position;
    if (af_effective.anchor_recovery) {
        low = af_effective.anchor_scan_lo_pulses;
        high = af_effective.anchor_scan_hi_pulses;
        center = (af_effective.anchor_center_pulses + af_effective.anchor_near_pulses) / 2;
    } else if (af_contrast.prior_valid) {
        center = af_contrast.prior;
        radius = abs_int(center - position) / 2;
        if (radius < af_effective.contrast_prior_radius) radius = af_effective.contrast_prior_radius;
        low = clamp_int(center - radius, low, high);
        high = clamp_int(center + radius, low, high);
    } else return;
    if (high - low < af_effective.contrast_prior_radius) return;
    ascending = position < center;
    FM_FocusScan_setRange(ascending ? low : high, ascending ? high : low);
    FM_FocusScan_setDescending(!ascending);
    af_contrast_scan_bounded = 1;
    ++af_contrast.bounded;
}

/* A centered average associates the result with the middle exposure's lens
 * pose, not the latest pose. This avoids a window/2-sample target bias. */
static void add_sample(int position, unsigned int value)
{
    int n = af_contrast.count, w = search_window(), i, center;
    unsigned long long total = 0;
    unsigned int filtered, peak, drop, residual;
    if (n == AF_CONTRAST_CAPACITY) return;
    if (n && position == af_contrast.points[n-1].position) return;
    af_contrast.points[n].position = position;
    af_contrast.points[n].value = value;
    af_contrast.points[n].smooth = 0;
    af_contrast.count = ++n; ++af_contrast.samples;
    if (n < w) return;
    center = n - 1 - w/2;
    for (i = n - w; i < n; ++i) total += af_contrast.points[i].value;
    filtered = total / w;
    af_contrast.points[center].smooth = filtered;
    residual = af_contrast.points[center].value > filtered ?
        af_contrast.points[center].value - filtered : filtered - af_contrast.points[center].value;
    af_contrast.noise = ((unsigned long long)af_contrast.noise * 3U + residual) / 4U;
    if (af_contrast.best < 0 || filtered > af_contrast.points[af_contrast.best].smooth) {
        af_contrast.best = center;
        af_contrast.drops = 0; af_contrast.confirmed = 0;
        return;
    }
    peak = af_contrast.points[af_contrast.best].smooth;
    drop = (unsigned long long)peak * af_effective.drop_percent / 100;
    /* Recorded banks flicker ~+/-10%. Require a 20% raw or 10% averaged
     * drop, and twice the measured high-frequency residual if larger. */
    residual = (unsigned long long)peak * af_effective.contrast_flicker_percent * (w == 1 ? 2 : 1) / 100;
    if (residual > drop) drop = residual;
    total = (unsigned long long)af_contrast.noise * af_effective.contrast_noise_percent / 100;
    if (total > drop) drop = total > 0xffffffffU ? 0xffffffffU : total;
    total = (unsigned long long)af_contrast.points[w/2].smooth *
        (100 + af_effective.contrast_min_rise_percent) / 100;
    if (peak > total && af_contrast.best >= w/2 + fit_samples()/2 && peak - filtered >= drop &&
        center >= af_contrast.best + fit_samples()/2) {
        ++af_contrast.drops;
        if (af_contrast.drops >= af_effective.drop_samples) af_contrast.confirmed = 1;
    } else af_contrast.drops = 0;
}

static void sampled(const struct FM_FocusScanSampled *sample)
{
    int row, col, width = sample->width, height = sample->height, selected = 0, index;
    unsigned long long total = 0;
    unsigned int brightness = 0;
    unsigned char rejected[64] = {0};
    if (!af_contrast.active ||
        (!af_effective.contrast_search && !af_effective.contrast_processing)) return;
    /* The histogram belongs to this very exposure.
     * Expand gamma first; square the correction because the energy plane is
     * squared. */
    if (af_effective.contrast_processing) {
        unsigned long long brightness_sum = 0, count = 0;
        for (index = 0; index < FM_FOCUS_SCAN_LUMA_BINS; ++index) {
            unsigned int linear = index < 128 ? linear_brightness[index] : 65535;
            brightness_sum += (unsigned long long)sample->luma[index] * linear;
            count += sample->luma[index];
        }
        brightness = count ? brightness_sum / count : 0;
        if (brightness && !af_contrast.reference_brightness) af_contrast.reference_brightness = brightness;
        for (row = 0; row < height; ++row) for (col = 0; col < width; ++col) {
            unsigned int value = sample->energy[row][col];
            unsigned long long scaled;
            if (value == FM_FOCUS_SCAN_SATURATED) {
                sample->energy[row][col] = 0;
                rejected[row*8+col] = 1;
                ++af_contrast.rejected_cells;
            } else if (brightness) {
                /* Divide in two steps to keep the U64 product bounded. */
                scaled = (unsigned long long)value * af_contrast.reference_brightness / brightness;
                if (scaled > 0xffffffffU) scaled = 0xffffffffU;
                scaled = scaled * af_contrast.reference_brightness / brightness;
                sample->energy[row][col] = scaled > 0xfffffffeU ? 0xfffffffeU : scaled;
            }
        }
    }
    if (af_effective.contrast_search) {
        for (row = 0; row < height; ++row) for (col = 0; col < width; ++col)
            if (sample->in_area[row*8+col]) {
                unsigned int value = af_effective.contrast_plane ?
                    sample->energy[row][col] : sample->first[row][col];
                if (dark_mixed_search() && value != FM_FOCUS_SCAN_SATURATED) {
                    unsigned long long energy = sample->energy[row][col];
                    /* The stock-visible energy plane already has power two.
                     * Apply the two remaining factors only to our metric. */
                    if (brightness) {
                        energy = energy * af_contrast.reference_brightness / brightness;
                        if (energy > 0xffffffffU) energy = 0xffffffffU;
                        energy = energy * af_contrast.reference_brightness / brightness;
                    }
                    energy = value + energy*3/20;
                    value = energy > 0xfffffffeU ? 0xfffffffeU : energy;
                }
                if (value != FM_FOCUS_SCAN_SATURATED && (!af_effective.contrast_plane || !rejected[row*8+col])) {
                    total += value; ++selected;
                }
            }
        if (selected && !af_contrast.fitted) add_sample(sample->position, total / selected);
    }
}
FM_ON(FM_FocusScanSampled, sampled);

static int fit_peak(void);

static void stop_asked(const struct FM_FocusScanStopAsked *asked)
{
    if (!af_effective.contrast_search || !af_contrast.active) return;
    *asked->stop = 0;
    /* Endpoint/count termination remains in stock capture machinery. */
    /* Without a supported range prior, a local maximum can be a weak far
     * background bump. Observe the full stock plan before fitting its best
     * peak; only a bounded scan has enough context for early completion. */
    if (!af_contrast_scan_bounded || dark_mixed_search()) return;
    if (af_contrast.fitted || (af_contrast.confirmed && fit_peak())) {
        ++af_contrast.stops;
        *asked->stop = 1;
    }
}
FM_ON(FM_FocusScanStopAsked, stop_asked);

/* Round to the nearest position. Only a nonnegative value is converted: the
 * X70's stock double conversion under the compiler's name is the unsigned one. */
static int round_position(double x)
{ return x < 0 ? -(int)(0.5-x) : (int)(x+0.5); }

/* Least-squares quadratic on 3/5 actual exposure positions. Reject
 * singular/convex fits and extrapolation. */
static int fit_peak(void)
{
    double matrix[3][4] = {{0}}, powers[5], x, y, divisor, factor;
    int best = af_contrast.best, radius = fit_samples() / 2, mixed = dark_mixed_search();
    int i, r, c, position, target, left, right;
    if (best < 0 || (!af_contrast.confirmed && !mixed)) return 0;
    if (mixed) {
        unsigned int peak = af_contrast.points[best].smooth;
        /* Prefer the first strong maximum along the scan: a later noisy
         * sample on the broad dark plateau need not define its center. */
        for (i = 1; i < af_contrast.count-1; ++i)
            if ((unsigned long long)af_contrast.points[i].smooth*100 >=
                    (unsigned long long)peak*85 &&
                af_contrast.points[i].smooth > af_contrast.points[i-1].smooth &&
                af_contrast.points[i].smooth >= af_contrast.points[i+1].smooth) {
                best = i; break;
            }
    }
    position = af_contrast.points[best].position;
    target = position;
    if (mixed && af_contrast.count >= 5) {
        int second = -1, begin = best > 3 ? best-3 : 1;
        unsigned int peak = af_contrast.points[best].smooth;
        /* A shallow dip between comparable nearby maxima is a broad peak,
         * not evidence that either noisy sample is its center. The recorded
         * dark screen selected 95% peaks, 80% valley and a three-step gap. */
        for (i = begin; i < af_contrast.count-1 && i <= best+3; ++i) {
            unsigned int value = af_contrast.points[i].smooth;
            if ((i-best > -2 && i-best < 2) ||
                (unsigned long long)value*100 < (unsigned long long)peak*95 ||
                value <= af_contrast.points[i-1].smooth ||
                value < af_contrast.points[i+1].smooth) continue;
            for (r = i < best ? i : best; r <= (i > best ? i : best); ++r)
                if ((unsigned long long)af_contrast.points[r].smooth*5 <
                    (unsigned long long)peak*4) break;
            if (r <= (i > best ? i : best)) continue;
            if (second < 0 || value > af_contrast.points[second].smooth) second = i;
        }
        if (second >= 0) {
            target = (position + af_contrast.points[second].position)/2;
            goto accept;
        }
    }
    if (best < radius + search_window()/2 ||
        best + radius >= af_contrast.count - search_window()/2) {
        if (mixed && af_contrast.count >= 5 && af_contrast.points[best].smooth) goto accept;
        return 0;
    }
    for (i = best-radius; i <= best+radius; ++i) {
        x = af_contrast.points[i].position - position;
        y = af_contrast.points[i].smooth;
        powers[0] = 1;
        for (r = 1; r < 5; ++r) powers[r] = powers[r-1]*x;
        for (r = 0; r < 3; ++r) {
            for (c = 0; c < 3; ++c) matrix[r][c] += powers[r+c];
            matrix[r][3] += y*powers[r];
        }
    }
    for (r = 0; r < 3; ++r) {
        divisor = matrix[r][r];
        if (divisor == 0) { if (mixed) goto accept; return 0; }
        for (c = r; c < 4; ++c) matrix[r][c] /= divisor;
        for (i = 0; i < 3; ++i) if (i != r) {
            factor = matrix[i][r];
            for (c = r; c < 4; ++c) matrix[i][c] -= factor*matrix[r][c];
        }
    }
    if (matrix[2][3] >= 0) { if (mixed) goto accept; return 0; }
    x = -matrix[1][3]/(2*matrix[2][3]);
    left = af_contrast.points[best-1].position - position;
    right = af_contrast.points[best+1].position - position;
    if (x < (left < right ? left : right) || x > (left > right ? left : right)) {
        if (mixed) goto accept;
        return 0;
    }
    target = position + round_position(x);
accept:
    af_contrast.fit_position = target;
    af_contrast.fitted = 1; ++af_contrast.fits;
    af_contrast_candidate.valid = 1;
    af_contrast_candidate.position = af_contrast.fit_position;
    return 1;
}

/* Reuse the existing fit's support, drop, curvature and interpolation
 * checks. A3 adds no threshold or new contrast-confidence policy. */
static int confident_peak(void)
{
    return af_effective.contrast_search &&
        ((af_contrast.active && (af_contrast.fitted || fit_peak())) ||
         af_contrast_candidate.valid);
}

static void reporting(const struct FM_FocusScanReporting *report)
{
    if (confident_peak()) {
        /* Retain a confirmed candidate through a subsequent unfit scan. */
        report->answer->report = FM_FOCUS_REPORT_SCANNED;
        report->answer->position = af_contrast_candidate.position;
    } else if (af_effective.pd_target_protection && af_contrast_pd.valid) {
        report->answer->report = FM_FOCUS_REPORT_MEASURED;
        report->answer->position = af_contrast_pd.position;
        report->answer->target_frame = af_contrast_pd.conversion;
        report->answer->frame = af_contrast_pd.direction;
        ++af_contrast_pd.restored;
    }
}
FM_ON(FM_FocusScanReporting, reporting);

static void reported(void)
{
    af_contrast.active = 0;
}
FM_ON(FM_FocusScanReported, reported);

static void fit_starting(const struct FM_FocusScanFitStarting *fit)
{
    if (!af_effective.contrast_search) return;
    ++af_contrast_callbacks.posts;
    if (af_contrast.active && fit->is_scan) {
        ++af_contrast_callbacks.intercepted;
        *fit->hear = 1;
    }
}
FM_ON(FM_FocusScanFitStarting, fit_starting);

static void fitted(const struct FM_FocusScanFitted *fit)
{
    unsigned int record = af_contrast_callbacks.callbacks++;
    if (record < 8) {
        af_contrast_callbacks.records[record].active = af_contrast.active;
        af_contrast_callbacks.records[record].fitted = af_contrast.fitted;
        af_contrast_callbacks.records[record].status = fit->status;
        af_contrast_callbacks.records[record].point_index = fit->point;
        af_contrast_callbacks.records[record].original_position = fit->position;
        af_contrast_callbacks.records[record].applied_position = AF_CONTRAST_NO_POSITION;
    }
    if (af_effective.contrast_search && af_contrast.active &&
        (af_contrast.fitted || fit_peak())) {
        /* Publish the confirmed target before stock decides whether another
         * scan is needed, rather than losing the fit in the next plan's reset. */
        *fit->answer = af_contrast.fit_position;
        *fit->answered = 1;
        ++af_contrast_callbacks.rewritten;
        if (fit->point >= fit->points) ++af_contrast_callbacks.invalid_index;
        if (record < 8) af_contrast_callbacks.records[record].applied_position = af_contrast.fit_position;
    }
}
FM_ON(FM_FocusScanFitted, fitted);
