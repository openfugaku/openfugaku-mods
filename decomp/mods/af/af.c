/* Configurable AF-S hooks. No factory configuration writes. */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_json.h"
#include "fm_focus_af.h"
#include "fm_focus_scan.h"
#include "af.h"
#include "x70_json.h"
#include <stddef.h>

/* The schema is exported so AFBench uses the built C ABI, not a Python
 * parameter/default table. Each row is six 32-bit words on ARM. */
struct af_config_key {
    const char *name;
    int min, max, initial;
    unsigned int offset;
    int rule;
};
const struct af_config_key af_schema[] = {
#define AF_KEY(key, min, max, initial, rule) {#key, min, max, initial, offsetof(struct af_config, key), rule},
#include "../lib/settings/generated/af_config.def"
#undef AF_KEY
};
FM_NATIVE_SETTINGS_SHARED struct af_config af_effective = {
#define AF_KEY(key, min, max, initial, rule) initial,
#include "../lib/settings/generated/af_config.def"
#undef AF_KEY
};
FM_NATIVE_SETTINGS_SHARED struct af_config af_candidate = {
#define AF_KEY(key, min, max, initial, rule) initial,
#include "../lib/settings/generated/af_config.def"
#undef AF_KEY
};
FM_NATIVE_SETTINGS_SHARED int af_status, af_error_key;
FM_NATIVE_SETTINGS_SHARED unsigned int af_capture_held;
FM_NATIVE_SETTINGS_SHARED static struct af_config af_capture_saved;

/* Scene acquisition and genuine-stock traces suspend every optional policy.
 * Keep a pending settings load in the saved configuration until restoration. */
void af_capture_stock(int hold)
{
    unsigned int i;
    if (hold && !af_capture_held) {
        af_capture_saved = af_effective;
        af_capture_held = 1;
        for (i = 0; i < sizeof af_schema / sizeof af_schema[0]; ++i)
            if (af_schema[i].min == 0 && af_schema[i].max == 1)
                *(int *)((char *)&af_effective + af_schema[i].offset) = 0;
    } else if (!hold && af_capture_held) {
        af_effective = af_capture_saved;
        af_capture_held = 0;
    }
}

int af_setup(const struct af_config *candidate)
{
    unsigned int index;
    af_status = -22;
    af_error_key = 0;
    if (!candidate) return af_status;
    for (index = 0; index < sizeof af_schema / sizeof af_schema[0]; ++index) {
        const struct af_config_key *key = &af_schema[index];
        int value = *(const int *)((const char *)candidate + key->offset);
        af_error_key = index + 1;
        if (value < key->min || value > key->max ||
            (key->rule == 1 && !(value & 1))) return af_status;
        if (key->rule == 2 && value) {
            af_status = -95;
            return af_status;
        }
    }
    af_error_key = 25;
    if (candidate->anchor_scan_hi_pulses - candidate->anchor_scan_lo_pulses < 100)
        return af_status;
    af_error_key = 31;
    if (candidate->contrast_prior_min_shift > candidate->contrast_prior_max_shift)
        return af_status;
    af_error_key = 35;
    if (candidate->pd_pair_policy &&
        (!candidate->multi_frame_pdaf || candidate->pd_frames != 2)) return af_status;
    af_error_key = 49;
    if (candidate->xe2_focus && candidate->multi_frame_pdaf) return af_status;
    if (af_capture_held) af_capture_saved = *candidate;
    else af_effective = *candidate;
    af_error_key = 0;
    af_status = 0;
    return 0;
}

/* Schema-generated storage type; mod-specific publication stays here. */
#include "../lib/settings/generated/af.h"
static int settings_decode(const char *text,int length)
{
    settings_af_t candidate;
    if(json_parse_settings_af_with_len(text,length,&candidate))return -22;
    struct af_config next;
    next.multi_frame_pdaf=candidate.multi_frame_pdaf;
    next.contrast_processing=candidate.contrast_processing;
    next.contrast_search=candidate.contrast_search;
    next.stock_policy=candidate.stock_policy;
    next.failure_fallback=candidate.failure_fallback;
    next.anchor_recovery=candidate.anchor_recovery;
    next.diagnostic_sweep=candidate.diagnostic_sweep;
    next.pd_frames=candidate.pd_frames;
    next.contrast_window=candidate.contrast_window;
    next.peak_fit_samples=candidate.peak_fit_samples;
    next.drop_percent=candidate.drop_percent;
    next.drop_samples=candidate.drop_samples;
    next.policy_e02d=candidate.policy_e02d;
    next.policy_e040=candidate.policy_e040;
    next.policy_e041=candidate.policy_e041;
    next.fallback_target=candidate.fallback_target;
    next.anchor_steps=candidate.anchor_steps;
    next.anchor_near_pulses=candidate.anchor_near_pulses;
    next.sweep_step_pulses=candidate.sweep_step_pulses;
    next.sweep_frames=candidate.sweep_frames;
    next.anchor_center_pulses=candidate.anchor_center_pulses;
    next.anchor_min_move_pulses=candidate.anchor_min_move_pulses;
    next.anchor_restrict_scan=candidate.anchor_restrict_scan;
    next.anchor_scan_lo_pulses=candidate.anchor_scan_lo_pulses;
    next.anchor_scan_hi_pulses=candidate.anchor_scan_hi_pulses;
    next.contrast_plane=candidate.contrast_plane;
    next.contrast_flicker_percent=candidate.contrast_flicker_percent;
    next.contrast_noise_percent=candidate.contrast_noise_percent;
    next.contrast_prior_lines=candidate.contrast_prior_lines;
    next.contrast_prior_min_shift=candidate.contrast_prior_min_shift;
    next.contrast_prior_max_shift=candidate.contrast_prior_max_shift;
    next.contrast_prior_spread=candidate.contrast_prior_spread;
    next.contrast_prior_radius=candidate.contrast_prior_radius;
    next.contrast_min_rise_percent=candidate.contrast_min_rise_percent;
    next.pd_pair_policy=candidate.pd_pair_policy;
    next.policy_fb1c=candidate.policy_fb1c;
    next.pd_estimate_recovery=candidate.pd_estimate_recovery;
    next.contrast_dark_mix=candidate.contrast_dark_mix;
    next.pd_target_protection=candidate.pd_target_protection;
    next.policy_e160=candidate.policy_e160;
    next.policy_e161=candidate.policy_e161;
    next.policy_e162=candidate.policy_e162;
    next.policy_e163=candidate.policy_e163;
    next.policy_e164=candidate.policy_e164;
    next.policy_e165=candidate.policy_e165;
    next.policy_e03a=candidate.policy_e03a;
    next.policy_e043=candidate.policy_e043;
    next.remeasure_dark_margin=candidate.remeasure_dark_margin;
    next.xe2_focus=candidate.xe2_focus;
    next.pd_far_correction=candidate.pd_far_correction;
    next.pd_far_gain=candidate.pd_far_gain;
    next.pd_far_threshold=candidate.pd_far_threshold;
    next.scan_limit=candidate.scan_limit;
    next.scan_near_limit_pulses=candidate.scan_near_limit_pulses;
    if(af_setup(&next))return af_status;
    af_candidate=next;
    return 1;
}
static int settings_encode(struct x70_json_writer *writer)
{
    settings_af_t candidate;
    json_defaults_settings_af(&candidate);
    candidate.multi_frame_pdaf=af_candidate.multi_frame_pdaf;
    candidate.contrast_processing=af_candidate.contrast_processing;
    candidate.contrast_search=af_candidate.contrast_search;
    candidate.stock_policy=af_candidate.stock_policy;
    candidate.failure_fallback=af_candidate.failure_fallback;
    candidate.anchor_recovery=af_candidate.anchor_recovery;
    candidate.diagnostic_sweep=af_candidate.diagnostic_sweep;
    candidate.pd_frames=af_candidate.pd_frames;
    candidate.contrast_window=af_candidate.contrast_window;
    candidate.peak_fit_samples=af_candidate.peak_fit_samples;
    candidate.drop_percent=af_candidate.drop_percent;
    candidate.drop_samples=af_candidate.drop_samples;
    candidate.policy_e02d=af_candidate.policy_e02d;
    candidate.policy_e040=af_candidate.policy_e040;
    candidate.policy_e041=af_candidate.policy_e041;
    candidate.fallback_target=af_candidate.fallback_target;
    candidate.anchor_steps=af_candidate.anchor_steps;
    candidate.anchor_near_pulses=af_candidate.anchor_near_pulses;
    candidate.sweep_step_pulses=af_candidate.sweep_step_pulses;
    candidate.sweep_frames=af_candidate.sweep_frames;
    candidate.anchor_center_pulses=af_candidate.anchor_center_pulses;
    candidate.anchor_min_move_pulses=af_candidate.anchor_min_move_pulses;
    candidate.anchor_restrict_scan=af_candidate.anchor_restrict_scan;
    candidate.anchor_scan_lo_pulses=af_candidate.anchor_scan_lo_pulses;
    candidate.anchor_scan_hi_pulses=af_candidate.anchor_scan_hi_pulses;
    candidate.contrast_plane=af_candidate.contrast_plane;
    candidate.contrast_flicker_percent=af_candidate.contrast_flicker_percent;
    candidate.contrast_noise_percent=af_candidate.contrast_noise_percent;
    candidate.contrast_prior_lines=af_candidate.contrast_prior_lines;
    candidate.contrast_prior_min_shift=af_candidate.contrast_prior_min_shift;
    candidate.contrast_prior_max_shift=af_candidate.contrast_prior_max_shift;
    candidate.contrast_prior_spread=af_candidate.contrast_prior_spread;
    candidate.contrast_prior_radius=af_candidate.contrast_prior_radius;
    candidate.contrast_min_rise_percent=af_candidate.contrast_min_rise_percent;
    candidate.pd_pair_policy=af_candidate.pd_pair_policy;
    candidate.policy_fb1c=af_candidate.policy_fb1c;
    candidate.pd_estimate_recovery=af_candidate.pd_estimate_recovery;
    candidate.contrast_dark_mix=af_candidate.contrast_dark_mix;
    candidate.pd_target_protection=af_candidate.pd_target_protection;
    candidate.policy_e160=af_candidate.policy_e160;
    candidate.policy_e161=af_candidate.policy_e161;
    candidate.policy_e162=af_candidate.policy_e162;
    candidate.policy_e163=af_candidate.policy_e163;
    candidate.policy_e164=af_candidate.policy_e164;
    candidate.policy_e165=af_candidate.policy_e165;
    candidate.policy_e03a=af_candidate.policy_e03a;
    candidate.policy_e043=af_candidate.policy_e043;
    candidate.remeasure_dark_margin=af_candidate.remeasure_dark_margin;
    candidate.xe2_focus=af_candidate.xe2_focus;
    candidate.pd_far_correction=af_candidate.pd_far_correction;
    candidate.pd_far_gain=af_candidate.pd_far_gain;
    candidate.pd_far_threshold=af_candidate.pd_far_threshold;
    candidate.scan_limit=af_candidate.scan_limit;
    candidate.scan_near_limit_pulses=af_candidate.scan_near_limit_pulses;
    return json_emit_settings_af(&candidate,0,writer);
}
char af_settings_buffer[2048];
/* An SD card read's destination, like SETTINGS.JSN's text. */
static char af_document[X70_SETTINGS_DOCUMENT_BYTES] FM_JSON_FILE_TEXT(settings_af_text) __attribute__((aligned(64)));
FM_NATIVE_SETTINGS_SHARED struct x70_settings_file af_settings = {
    .section="experimental",.filename="AF.JSN",.decode=settings_decode,.encode=settings_encode,
    .buffer=af_settings_buffer,.buffer_size=sizeof af_settings_buffer,
    .document_text=af_document,
};

/* Direct parser entry for tests/tools: same applied callback as card load. */
int af_parse(int length)
{
    int used = x70_settings_parse(&af_settings, length);
    return used;
}
FM_NATIVE_SETTINGS_SHARED void * volatile af_entries[] = {(void *)af_setup, (void *)af_parse, (void *)af_session_probe, (void *)af_capture_stock};

static void af_boot(void)
{
    (void)af_entries[0]; /* retain setup and parser tool entries */
    (void)af_entries[2]; /* retain the bounded session metering entry */
    af_setup(&af_candidate);
    x70_settings_start(&af_settings, 300);
}
FM_ON(FM_BootScreenOn, af_boot);

/* The body has decided what follows a phase measurement. */
static void decided(void)
{
    int estimate_claimed = 0;
    if (af_effective.pd_far_correction) af_pd_far_decision();
    if (af_effective.xe2_focus) estimate_claimed = af_donor_decision();
    if (!estimate_claimed && af_effective.pd_estimate_recovery)
        estimate_claimed = af_pd_estimate_decision();
    if (af_effective.contrast_search || af_effective.pd_target_protection) af_contrast_decision();
    if (af_effective.anchor_recovery && !estimate_claimed) af_recover_decision();
    if (af_menu.range && !af_capture_held) af_range_decision();
}
FM_ON(FM_FocusAfDecided, decided);

static void planned(void)
{
    if (af_effective.anchor_recovery) af_recover_plan();
    if (af_scan_limit_on()) af_scan_limit_plan();
    if (af_effective.contrast_search || af_effective.contrast_processing) af_contrast_prepare();
}
FM_ON(FM_FocusScanPlanned, planned);

FM_FEATURE("AF RECOVERY");
