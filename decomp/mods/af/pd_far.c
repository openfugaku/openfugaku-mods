/* Large-defocus PD drive correction and S1 contrast-scan near limit.
 *
 * pd_far_correction: recorded camera sweeps show
 * that a valid stock PD reading over-estimates large defocus: past ~250
 * pulses the drive overshoots focus by 13-45%, so stock needs a third
 * reading (a camera trial from 500: 500 -> -109 -> 109 -> 84). Only an outcome-0 decision (drive, then
 * measure again) is changed: the part of the move beyond pd_far_threshold
 * is scaled by pd_far_gain/1000. Stock still measures after the drive and
 * owns every lock, so a mis-scaled move costs a reading, never a false lock.
 * The target is bounded to the stock per-press limits (limits.c).
 *
 * scan_limit: clamps the near end of every S1 contrast scan plan to
 * scan_near_limit_pulses (206 = 0.3 m, -26 = 1 m; pulse = -119 +
 * 267 f^2 / (d - f), f = 18.5 mm), so a failed-PD sweep covers the chosen
 * range instead of the full stroke. Phase-detection drives are unchanged.
 */
#include "af.h"
#include "fm_focus_af.h"
#include "fm_focus_scan.h"

FM_NATIVE_SETTINGS_SHARED struct {
    unsigned int decisions, applied, clamped, declined, scans, scans_clamped;
    int last_error, last_target;
} af_pd_far;

void af_pd_far_decision(void)
{
    int origin, direction, internal_origin, candidate, error;
    int threshold = af_effective.pd_far_threshold;
    int target, bounded, bound;
    struct FM_FocusAfMeasurement m;
    ++af_pd_far.decisions;
    FM_FocusAf_measurement(&m);
    /* Valid reading, stock decided to drive and remeasure, central single
     * area. */
    if (m.outcome != FM_FOCUS_AF_MEASURE_AGAIN || m.quality != FM_FOCUS_AF_VALID ||
        !m.target_is_direct) return;
    origin = m.position;
    direction = m.frame;
    /* Same frame as the stock error: candidate and origin are both in the
     * limits' frame. */
    internal_origin = (short)FM_FocusAf_toLimitFrame(origin, direction);
    candidate = m.target;
    error = candidate - internal_origin;
    if (!af_math_far_target(origin, error, threshold, af_effective.pd_far_gain, &target)) return;
    bound = af_bound_s1_target(target, direction, &bounded);
    if (bound == AF_TARGET_REJECTED || bounded == origin) {
        ++af_pd_far.declined;
        return;
    }
    if (bound == AF_TARGET_CLAMPED) ++af_pd_far.clamped;
    ++af_pd_far.applied;
    af_pd_far.last_error = error;
    af_pd_far.last_target = bounded;
    FM_FocusAf_setDrive(bounded, direction);
}

void af_scan_limit_plan(void)
{
    struct FM_FocusScanPlan plan;
    int limit = af_range_near_limit();
    int bounded_start, bounded_end;
    ++af_pd_far.scans;
    if (af_range_extend_plan()) return;
    /* Keep stock when the plan is idle or lib/af-math keeps the scan. */
    FM_FocusScan_plan(&plan);
    if (plan.idle ||
        !af_math_clamp_scan(plan.start, plan.end, limit, &bounded_start, &bounded_end)) return;
    FM_FocusScan_setRange(bounded_start, bounded_end);
    ++af_pd_far.scans_clamped;
}
