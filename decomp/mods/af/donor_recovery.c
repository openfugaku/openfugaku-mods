/* X-E2 recovery: evaluate a failed first measurement again with the X-E2 4.11 /
 * X-T1 5.52 phase arithmetic, and spend its result on one drive. Donor validity
 * never becomes an AF lock: the drive is followed by a stock measurement.
 */
#include "af.h"
#include "fm_focus_af.h"
#include "fm_focus_phase.h"
#include <string.h>

/* Per-press, 12 words. Cached input is private; no donor quality is published
 * to the stock AF result. skip_reason: 1 request, 2 stale, 3 quality,
 * 4 target bounds. spent owns the existing one-move recovery budget. */
FM_NATIVE_SETTINGS_SHARED struct {
    unsigned int presses, captured_mask, evaluated, spent, moves, group;
    int origin, target, step;
    unsigned int state, valid_lines, skip_reason;
} af_donor;

void af_donor_begin(const struct FM_FocusPhaseStarting *measurement)
{
    struct FM_FocusAfMeasurement m;
    if (!af_effective.xe2_focus || af_effective.multi_frame_pdaf) return;
    if (measurement->count != 0 || !measurement->half_press) return;
    memset(&af_donor, 0, sizeof af_donor);
    af_donor.presses = 1;
    af_donor.skip_reason = 1;
    if (!measurement->described || !measurement->point || !measurement->groups_known ||
        !measurement->areas || measurement->areas > 6 || !FM_FocusPhase_keep()) return;
    FM_FocusAf_measurement(&m);
    af_donor.origin = m.position;
    af_donor.skip_reason = 0;
}

void af_donor_capture(void)
{
    unsigned int kept;
    if (!af_effective.xe2_focus) return;
    kept = FM_FocusPhase_keepGroup();
    if (kept) af_donor.captured_mask = kept;
}

int af_donor_decision(void)
{
    unsigned int group;
    struct FM_FocusAfMeasurement m;
    if (af_donor.spent) return 1;
    FM_FocusAf_measurement(&m);
    if (m.count != 1 || m.quality != FM_FOCUS_AF_FAILED ||
        (m.outcome != FM_FOCUS_AF_FALLBACK && m.outcome != FM_FOCUS_AF_SCAN)) return 0;
    if (!FM_FocusPhase_useKept()) {
        af_donor.skip_reason = 2;
        return 0;
    }
    for (group = 0; group < 2; ++group) {
        struct FM_FocusPhaseGroup result;
        int step, bounded;
        long long target;
        if (!FM_FocusPhase_evaluateKept(group, &result)) continue;
        ++af_donor.evaluated;
        af_donor.state = result.quality;
        af_donor.valid_lines = result.valid_lines;
        /* Keep every aggregate/motion gate. Edge/marginal results do not
         * qualify; the guarded five-point adaptation is not used as a lock. */
        if (af_donor.state != FM_FOCUS_AF_VALID || af_donor.valid_lines < 2 || result.flags != 0) {
            af_donor.skip_reason = 3;
            continue;
        }
        step = result.defocus;
        /* Relative X70-derived step uses the saved command frame, exactly
         * as existing A1 recovery. PAF absolute position can differ from it. */
        target = (long long)m.position + step;
        if (!step || target < -32768 || target > 32767) {
            af_donor.skip_reason = 4;
            continue;
        }
        /* The shared stock bound (limits.c); a donor step is a lock
         * candidate, so a target beyond a limit is rejected, not clamped. */
        if (af_bound_s1_target((int)target, m.frame, &bounded) != AF_TARGET_IN_RANGE) {
            af_donor.skip_reason = 4;
            continue;
        }
        af_donor.spent = 1;
        ++af_donor.moves;
        af_donor.group = group;
        af_donor.step = step;
        af_donor.target = target;
        af_donor.skip_reason = 0;
        FM_FocusAf_driveAndMeasure((int)target, m.frame);
        return 1;
    }
    return 0;
}
