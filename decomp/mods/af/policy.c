/* See STOCK-POLICY.md for key reads and stock calibration units. */
#include "af.h"
#include "fm_focus_af.h"

FM_NATIVE_SETTINGS_SHARED struct af_remeasure_diagnostics af_remeasure;
FM_NATIVE_SETTINGS_SHARED unsigned int af_session_enabled, af_session_read_count, af_session_overflow;
FM_NATIVE_SETTINGS_SHARED struct af_session_meter af_session_meter;
FM_NATIVE_SETTINGS_SHARED struct af_session_read af_session_reads[64];

/* Same stock query ABI as the existing S1 brightness latch. No lens move,
 * eligibility call, settings write or storage request. Opt-in diagnostics
 * add queries and stores, so captured stock is instrumented stock. */
void af_session_probe(void)
{
    struct FM_FocusAfMeter m;
    FM_FocusAf_meter(&m);
    af_session_meter.press = af_remeasure.press;
    af_session_meter.brightness = m.brightness; af_session_meter.threshold = m.threshold;
    af_session_meter.margin = m.margin; af_session_meter.aperture_bin = m.aperture_bin;
    af_session_meter.gate_key = m.gate_key; af_session_meter.factory_gate = m.factory_gate;
    af_session_meter.baseline = m.baseline; af_session_meter.resource = m.resource;
    af_session_meter.bucket = m.bucket; af_session_meter.area_class = m.area_class;
    af_session_meter.item = m.item; af_session_meter.mode = m.mode;
}

/* S1 begin: read only the brightness gate, not the eligibility side effects of
 * stock's setup or its unrelated early returns. Keep this press's decision
 * latched across drives and follow-up measurements. */
static void preparing(void)
{
    struct FM_FocusAfMeter m;
    ++af_remeasure.press;
    if (af_session_enabled) af_session_read_count = af_session_overflow = 0;
    af_remeasure.evaluated = 0;
    af_remeasure.brightness = af_remeasure.threshold = af_remeasure.margin = 0;
    af_remeasure.cutoff = af_effective.remeasure_dark_margin;
    af_remeasure.gate_fired = af_remeasure.applied_keys = 0;
    if (af_effective.stock_policy) {
        FM_FocusAf_meter(&m);
        af_remeasure.brightness = m.brightness;
        af_remeasure.threshold = m.threshold;
        af_remeasure.margin = m.margin;
        af_remeasure.evaluated = 1;
        af_remeasure.gate_fired = af_remeasure.margin < af_remeasure.cutoff;
    }
}
FM_ON(FM_FocusAfPreparing, preparing);

static void prepared(void)
{
    if (af_session_enabled) af_session_probe();
}
FM_ON(FM_FocusAfPrepared, prepared);

static void input_asked(const struct FM_FocusAfInputAsked *asked)
{
    int value = -1;
    if (af_effective.stock_policy) {
        switch (asked->input) {
        case FM_FOCUS_AF_SCAN_AFTER_MARGINAL: value = af_effective.policy_e02d; break;
        case FM_FOCUS_AF_CENTRAL_FIRST_TOLERANCE:
            if (af_remeasure.evaluated && af_remeasure.gate_fired) {
                value = af_effective.policy_e03a;
                if (value >= 0) af_remeasure.applied_keys |= 1;
            }
            break;
        case FM_FOCUS_AF_GENERAL_FIRST_TOLERANCE: value = af_effective.policy_e040; break;
        case FM_FOCUS_AF_GENERAL_NEXT_TOLERANCE: value = af_effective.policy_e041; break;
        case FM_FOCUS_AF_CLASS6_FIRST_TOLERANCE:
            if (af_remeasure.evaluated && af_remeasure.gate_fired) {
                value = af_effective.policy_e043;
                if (value >= 0) af_remeasure.applied_keys |= 2;
            }
            break;
        case FM_FOCUS_AF_SCAN_AFTER_IN_FOCUS: value = af_effective.policy_fb1c; break;
        case FM_FOCUS_AF_OTHER_INPUT: break;
        }
    }
    value = value < 0 ? FM_FocusAf_storedInput(asked->key) : value;
    if (af_session_enabled) {
        if (af_session_read_count < 64) {
            struct af_session_read *r = &af_session_reads[af_session_read_count++];
            r->key = asked->key; r->raw = value; r->press = af_remeasure.press;
        } else ++af_session_overflow;
    }
    *asked->value = value;
    *asked->answered = 1;
}
FM_ON(FM_FocusAfInputAsked, input_asked);

static void gate_asked(const struct FM_FocusAfGateAsked *asked)
{
    int value = -1;
    if (af_effective.stock_policy) {
        switch (asked->step) {
        case 0: value = af_effective.policy_e160; break;
        case 1: value = af_effective.policy_e161; break;
        case 2: value = af_effective.policy_e162; break;
        case 3: value = af_effective.policy_e163; break;
        case 4: value = af_effective.policy_e164; break;
        case 5: value = af_effective.policy_e165; break;
        }
    }
    /* Signed-reader boundary: negative overrides are values, except -1. */
    if (value == -1) return;
    *asked->value = value;
    *asked->answered = 1;
}
FM_ON(FM_FocusAfGateAsked, gate_asked);
