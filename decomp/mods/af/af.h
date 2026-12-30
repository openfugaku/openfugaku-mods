#ifndef X70_AF_H
#define X70_AF_H
#include "x70_settings.h"
#include "af_math.h"

struct af_config {
#define AF_KEY(key, min, max, initial, rule) int key;
#include "../lib/settings/generated/af_config.def"
#undef AF_KEY
};
/* No file reads: validate and publish a complete configuration. 0 succeeds;
 * -22 invalid parameter, -95 unimplemented feature. Failure retains the
 * preceding effective configuration. af_error_key is the 1-based schema row. */
int af_setup(const struct af_config *candidate);
extern struct af_config af_effective;
/* range.c: AF RANGE / AF MISS menu rows (SETTINGS.JSN section af_range).
 * range 0 FULL, 1 0.3 m to infinity, 2 1 m to infinity; miss 0 HOLD, 1 HYPERFOCAL.
 * Both 0 is byte-for-byte the configured behaviour. */
struct af_menu_state { int range, miss; };
extern struct af_menu_state af_menu;
struct af_range_counters { unsigned int plans, extended, clamped, parks; };
extern struct af_range_counters af_range_log;
extern unsigned int af_capture_held;
enum { AF_RANGE_NEAR_03M = 206, AF_RANGE_NEAR_1M = -26 };
/* Near end of the chosen range in pulses, or 0x7fff when the near end is open. */
int af_range_near_limit(void);
int af_scan_limit_on(void);
int af_fallback_on(void);
void af_range_press_begin(void);
int af_range_extend_plan(void);
void af_range_decision(void);
int af_miss_hyperfocal_pulses(void);
extern struct af_config af_candidate;
extern int af_status, af_error_key;
void af_recover_decision(void);
void af_recover_plan(void);
int af_pd_estimate_decision(void);
/* pd_far.c: shorten outcome-0 drives of valid large-defocus readings
 * (pd_far_correction) and bound S1 contrast scans (scan_limit). */
void af_pd_far_decision(void);
void af_scan_limit_plan(void);
/* limits.c: bound a command-frame S1 drive target to the stock per-press
 * focus limits exactly as the stock decision clamps its own. */
enum { AF_TARGET_IN_RANGE = AF_MATH_TARGET_IN_RANGE, AF_TARGET_CLAMPED = AF_MATH_TARGET_CLAMPED,
       AF_TARGET_REJECTED = AF_MATH_TARGET_REJECTED };
struct af_target_bound_log {
    unsigned int checks, clamped, rejected;
    int last_input, last_clamped;
};
extern struct af_target_bound_log af_target_bound;
int af_bound_s1_target(int command_target, int direction, int *bounded);
/* Per-S1 snapshot; schema s1-brightness-margin-v1, eight 32-bit words.
 * applied_keys: bit 0 e03a, bit 1 e043. 100 margin units = one stop. */
struct af_remeasure_diagnostics {
    unsigned int press, evaluated;
    int brightness, threshold, margin, cutoff;
    unsigned int gate_fired, applied_keys;
};
extern struct af_remeasure_diagnostics af_remeasure;
/* Optional session instrumentation; zero at boot and outside config.def.
 * Getter receipts are observations of executed hooks, never inferred banks. */
struct af_session_meter {
    int press, brightness, threshold, margin, gate_key, factory_gate;
    int aperture_bin, baseline, resource, bucket, area_class, item, mode;
};
struct af_session_read { unsigned int key; int raw; unsigned int press; };
extern unsigned int af_session_enabled, af_session_read_count, af_session_overflow;
extern struct af_session_meter af_session_meter;
extern struct af_session_read af_session_reads[64];
void af_session_probe(void);
/* contrast.c, for a decision and for a scan plan. */
void af_contrast_decision(void);
void af_contrast_prepare(void);
/* donor_recovery.c: 1 when the recovery owns this half-press's extra drive. */
struct FM_FocusPhaseStarting;
void af_donor_begin(const struct FM_FocusPhaseStarting *measurement);
void af_donor_capture(void);
int af_donor_decision(void);
#endif
