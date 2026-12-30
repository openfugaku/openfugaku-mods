/* Failed-PD estimate recovery.
 * Stock line defocus is used unscaled. No AF lock is fabricated: outcome 0
 * performs the stock drive and a new PD measurement. The target is bounded
 * to the stock per-press focus limits (limits.c): beyond a limit the lens is
 * driven to that limit and remeasured, as stock does with its own clamped
 * target; an estimate that would not move the lens falls to stock contrast.
 * The estimate itself is lib/af-math's af_math_pd_estimate over the lines.
 */
#include "af.h"
#include "fm_focus_af.h"

FM_NATIVE_SETTINGS_SHARED struct {
    unsigned int spent, decisions, estimates, group, lines;
    int target, mean_defocus;
    unsigned int clamped, declined;
    int unbounded_target;
} af_pd_estimate;

int af_pd_estimate_decision(void)
{
    int group, mean, target, bounded, bound;
    unsigned int count;
    struct af_math_pd_line lines[FM_FOCUS_AF_LINES];
    struct FM_FocusAfMeasurement m;
    ++af_pd_estimate.decisions;
    FM_FocusAf_measurement(&m);
    if (m.count == 1) {
        af_pd_estimate.spent = 0;
        af_pd_estimate.lines = 0;
    }
    /* A used estimate owns this press: second failure falls to stock sweep,
     * rather than adding blind anchors or another estimated drive. */
    if (af_pd_estimate.spent) return 1;
    if (m.count != 1 || m.quality != FM_FOCUS_AF_FAILED ||
        (m.outcome != FM_FOCUS_AF_FALLBACK && m.outcome != FM_FOCUS_AF_SCAN) ||
        !m.has_lines) return 0;
    for (group = 0; group < 2; ++group) {
        if (!FM_FocusAf_lines(0, group, lines)) continue;
        count = af_math_pd_estimate(lines, FM_FOCUS_AF_LINES, &mean);
        if (!count) continue;
        target = m.position + mean;
        /* Keep the stock signed-target ABI representable; never wrap. */
        if (target < -32768 || target > 32767) continue;
        /* Never command a move beyond the stock focus limits. */
        bound = af_bound_s1_target(target, m.frame, &bounded);
        if (bound == AF_TARGET_REJECTED ||
            bounded == m.position) {
            ++af_pd_estimate.declined;
            return 0;
        }
        if (bound == AF_TARGET_CLAMPED) ++af_pd_estimate.clamped;
        af_pd_estimate.unbounded_target = target;
        target = bounded;
        af_pd_estimate.spent = 1;
        ++af_pd_estimate.estimates;
        af_pd_estimate.group = group; af_pd_estimate.lines = count;
        af_pd_estimate.target = target;
        af_pd_estimate.mean_defocus = target-m.position;
        FM_FocusAf_driveAndMeasure(target, m.frame);
        return 1;
    }
    return 0;
}
