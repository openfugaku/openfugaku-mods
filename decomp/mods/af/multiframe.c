/* Retry failed single-point S1 PDAF before publishing its result. */
#include "af.h"
#include "fm_focus_af.h"
#include "fm_focus_phase.h"
#include <string.h>

#define PD_RETRY_MS 80U
#define PD_PAIR_START_PULSES 100
#define PD_PAIR_SUM_PULSES 160

/* Per-press diagnostics, all u32. abort: 0 none, 1 no fresh RAW, 2 changed
 * geometry/epoch, 3 extraction timeout/submission, 4 arithmetic range. */
FM_NATIVE_SETTINGS_SHARED struct {
    unsigned int frames_used, extra_frames, triggered, reason_flags;
    unsigned int retry_ms, abort_reason, last_frame_count, recovered;
    volatile unsigned int raw_epoch;
    unsigned int raw_base;
    unsigned int skip_reason, area_count, group_jobs, curve_samples;
} af_pd;

static void exposed(void)
{
    struct FM_FocusPhaseExposure exposure;
    if (!af_effective.multi_frame_pdaf) return;
    FM_FocusPhase_takeExposure(&exposure);
    af_pd.raw_base = exposure.storage;
    af_pd.raw_epoch = exposure.count;
}
FM_ON(FM_FocusPhaseExposed, exposed);

static void starting(const struct FM_FocusPhaseStarting *measurement)
{
    af_donor_begin(measurement);
    if (!af_effective.multi_frame_pdaf) return;
    if (measurement->count == 0) {
        unsigned int epoch = af_pd.raw_epoch, base = af_pd.raw_base;
        memset(&af_pd, 0, sizeof af_pd);
        af_pd.raw_epoch = epoch;
        af_pd.raw_base = base;
    }
    af_pd.frames_used++;
    af_pd.last_frame_count = 1;
    if (measurement->count != 0) { af_pd.skip_reason = 1; return; }
    /* The regular REC benchmark has six candidate areas and stops at the first
     * failed one. Retry that first area before its stop. Other multi-area
     * requests and CAF remain stock. */
    af_pd.area_count = measurement->areas;
    if (!measurement->half_press || !measurement->point) { af_pd.skip_reason = 2; return; }
    if (af_pd.area_count != 1 && !(af_pd.area_count >= 1 && af_pd.area_count <= 6 &&
                                  measurement->stops_at_first)) {
        af_pd.skip_reason = 3; return;
    }
    if (FM_FocusPhase_exposureOwed()) { af_pd.skip_reason = 8; return; }
    if (!measurement->groups_known) { af_pd.skip_reason = 4; return; }
    FM_FocusPhase_record();
}
FM_ON(FM_FocusPhaseStarting, starting);

static void group_read(const struct FM_FocusPhaseGroupRead *read)
{
    af_donor_capture();
    if (!read->recording) return;
    af_pd.group_jobs = read->jobs;
    af_pd.curve_samples = read->samples;
    if (!read->samples || read->samples > FM_FOCUS_PHASE_SAMPLES) af_pd.skip_reason = 5;
    else if (read->jobs != FM_FOCUS_PHASE_JOBS) af_pd.skip_reason = 6;
    else if (!read->same_exposure) af_pd.skip_reason = 7;
    else { FM_FocusPhase_recordGroup(); return; }
    FM_FocusPhase_stopRecording();
}
FM_ON(FM_FocusPhaseGroupRead, group_read);

/* The diagnostics' reason for a status that ends the retry. */
static unsigned int abort_reason(enum FM_FocusPhaseStatus status)
{
    switch (status) {
    case FM_FOCUS_PHASE_NO_EXPOSURE: return 1;
    case FM_FOCUS_PHASE_CHANGED: return 2;
    case FM_FOCUS_PHASE_RANGE: return 4;
    default: return 3;
    }
}

/* Whether a recorded result is one the retry improves. */
static int worth_repeating(const struct FM_FocusPhaseCombined *first, int paired)
{
    /* Success/marginal is already a usable stock first frame, even when A
     * failed and B served. Trigger only the stock failed packet's flags. */
    if (first->flags & FM_FOCUS_PHASE_MOVED) return 0;
    /* A is captured in every sweep repeat. B is often absent after an A
     * success, so the selected measured policy refines A only. */
    if (paired && !(first->recorded & 1)) return 0;
    if (paired && first->quality < FM_FOCUS_AF_FAILED) {
        if (first->group > 1 || !(first->recorded & (1U << first->group))) return 0;
        if (!first->defocus || first->defocus < -PD_PAIR_START_PULSES ||
            first->defocus > PD_PAIR_START_PULSES) return 0;
    } else if (first->quality != FM_FOCUS_AF_FAILED || !(first->flags & FM_FOCUS_PHASE_UNCLEAR)) return 0;
    return first->recorded == first->asked || (paired && first->asked_both && first->recorded == 1);
}

static void combined(const struct FM_FocusPhaseCombined *first)
{
    unsigned int group, frames;
    int paired = af_effective.pd_pair_policy;
    enum FM_FocusPhaseStatus status = FM_FOCUS_PHASE_OK;
    struct FM_FocusPhaseGroup result;
    if (!worth_repeating(first, paired)) return;
    af_pd.triggered++;
    af_pd.reason_flags |= first->flags;
    FM_FocusPhase_startRepeat(PD_RETRY_MS);
    for (frames = 2; frames <= (unsigned int)af_effective.pd_frames; frames++) {
        status = FM_FocusPhase_expose();
        if (status != FM_FOCUS_PHASE_OK) break;
        af_pd.frames_used++;
        af_pd.extra_frames++;
        status = FM_FocusPhase_prepare();
        if (status != FM_FOCUS_PHASE_OK) break;
        for (group = 0; group < 2; group++) {
            if (!(first->recorded & (1U << group))) continue;
            if (paired && group != 0) continue;
            status = FM_FocusPhase_addGroup(group, frames);
            if (status != FM_FOCUS_PHASE_OK) goto failed;
            if (!paired && group == 0 && first->asked_both) {
                FM_FocusPhase_group(0, &result);
                if (result.quality < FM_FOCUS_AF_FAILED) break;
            }
        }
        af_pd.last_frame_count = frames;
        if (paired) {
            /* Keep asymmetry and every other stock line/group test. Only A
             * has complete repeat coverage in the measured sweeps. */
            FM_FocusPhase_group(0, &result);
            if (result.quality >= FM_FOCUS_AF_FAILED || result.valid_lines < 2 ||
                result.defocus < -PD_PAIR_SUM_PULSES || result.defocus > PD_PAIR_SUM_PULSES) {
                /* A low-confidence sum must not replace a usable first measurement. */
                FM_FocusPhase_restore();
                break;
            }
        }
        if (FM_FocusPhase_combine(paired) < FM_FOCUS_AF_FAILED) { af_pd.recovered++; break; }
    }
failed:
    if (status != FM_FOCUS_PHASE_OK) {
        af_pd.abort_reason = abort_reason(status);
        FM_FocusPhase_restore();
    }
    af_pd.retry_ms += FM_FocusPhase_repeatTime();
}
FM_ON(FM_FocusPhaseCombined, combined);
