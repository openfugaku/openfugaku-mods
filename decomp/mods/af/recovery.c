/* The two-step AF recovery.
 * Moves remain the body's own drive-and-measure jobs.
 */
#include "af.h"
#include "fm_focus_af.h"
#include "fm_focus_scan.h"

FM_NATIVE_SETTINGS_SHARED struct {
    int spent, seen_valid, scan_pending;
    unsigned int decisions, recoveries, exhausted, plans, clamped;
    unsigned int anchors_bounded;
} af_recovery;

void af_recover_decision(void)
{
    struct FM_FocusAfMeasurement m;
    int anchor, distance, step, bounded;
    ++af_recovery.decisions;
    FM_FocusAf_measurement(&m);
    if (m.count <= 1) {
        af_recovery.spent = 0;
        af_recovery.seen_valid = 0;
        af_recovery.scan_pending = 0;
    }
    /* The prototype treats valid AND marginal results as seen-valid. */
    if (m.quality < FM_FOCUS_AF_FAILED) {
        af_recovery.seen_valid = 1;
        return;
    }
    if (af_recovery.seen_valid || (m.outcome != FM_FOCUS_AF_FALLBACK && m.outcome != FM_FOCUS_AF_SCAN)) return;
    step = af_recovery.spent;
    while (step < af_effective.anchor_steps) {
        anchor = step == 0 ? af_effective.anchor_center_pulses
                                        : af_effective.anchor_near_pulses;
        ++step;
        /* Anchors are stock-frame pulses: bound them like a stock target. */
        switch (af_bound_s1_target(anchor, m.frame, &bounded)) {
        case AF_TARGET_REJECTED: continue;
        case AF_TARGET_CLAMPED: ++af_recovery.anchors_bounded; anchor = bounded; break;
        }
        distance = anchor - m.position;
        if (distance < 0) distance = -distance;
        if (distance < af_effective.anchor_min_move_pulses) continue;
        af_recovery.spent = step;
        ++af_recovery.recoveries;
        FM_FocusAf_driveAndMeasure(anchor, m.frame);
        return;
    }
    if (m.outcome == FM_FOCUS_AF_SCAN) {
        ++af_recovery.exhausted;
        if (af_effective.anchor_restrict_scan) af_recovery.scan_pending = 1;
    }
}

static int clamp(int position)
{
    if (position < af_effective.anchor_scan_lo_pulses) return af_effective.anchor_scan_lo_pulses;
    if (position > af_effective.anchor_scan_hi_pulses) return af_effective.anchor_scan_hi_pulses;
    return position;
}

void af_recover_plan(void)
{
    struct FM_FocusScanPlan plan;
    int start, end, bounded_start, bounded_end;
    ++af_recovery.plans;
    if (!af_recovery.scan_pending) return;
    af_recovery.scan_pending = 0;
    FM_FocusScan_plan(&plan);
    if (plan.idle) return;
    start = plan.start;
    end = plan.end;
    bounded_start = clamp(start);
    bounded_end = clamp(end);
    if (start == end || bounded_start == bounded_end ||
        ((end - start) ^ (bounded_end - bounded_start)) < 0 ||
        (start == bounded_start && end == bounded_end)) return;
    FM_FocusScan_setRange(bounded_start, bounded_end);
    ++af_recovery.clamped;
}
