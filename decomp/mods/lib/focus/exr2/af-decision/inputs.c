/* The tolerances and method choices stock reads from its configuration while
 * it focuses. See af/STOCK-POLICY.md for key reads and stock calibration
 * units. No factory configuration writes. */
#include "api.h"
#include "x70mod.h"
#include "af_math.h"
#include "fm_event.h"
#include "../../include/fm_focus_af.h"

int configuration_read_byte(unsigned int key);

FM_NOTICE_EVENT_DEFINE(FM_FocusAfPreparing);
FM_NOTICE_EVENT_DEFINE(FM_FocusAfPrepared);
FM_EVENT_DEFINE(FM_FocusAfInputAsked);

/* S1 begin: request and exposure parameters have already been prepared. */
void FM_FocusExr2_prepareLimits(void)
{
    FM_FocusAfPreparing_emit();
    s54_initialize_s1_pdaf_limits_and_tolerances();
    FM_FocusAfPrepared_emit();
}

FM_HOOK_BL((unsigned int)&s53c_s1_begin + 0x18, FM_FocusExr2_prepareLimits);

static enum FM_FocusAfInput input_of(unsigned int key)
{
    switch (key) {
    case 0xe02d: return FM_FOCUS_AF_SCAN_AFTER_MARGINAL;
    case 0xe03a: return FM_FOCUS_AF_CENTRAL_FIRST_TOLERANCE;
    case 0xe040: return FM_FOCUS_AF_GENERAL_FIRST_TOLERANCE;
    case 0xe041: return FM_FOCUS_AF_GENERAL_NEXT_TOLERANCE;
    case 0xe043: return FM_FOCUS_AF_CLASS6_FIRST_TOLERANCE;
    case 0xfb1c: return FM_FOCUS_AF_SCAN_AFTER_IN_FOCUS;
    }
    return FM_FOCUS_AF_OTHER_INPUT;
}

int FM_FocusAf_storedInput(unsigned int key)
{
    return configuration_read_byte(key);
}

int FM_FocusExr2_readInput(unsigned int key)
{
    int value = 0, answered = 0;
    struct FM_FocusAfInputAsked asked = {input_of(key), key, &value, &answered};
    FM_FocusAfInputAsked_emit(&asked);
    return answered ? value : configuration_read_byte(key);
}

/* Metadata-only reference: taking the callee's function address changes GCC
 * 4.6's call-graph ordering and moves the X70 payload's linked functions. */
extern const unsigned char read_call_target __asm__("configuration_read_byte");
FM_HOOK_CALL(s54_read_indexed_buffer_setting, read_call_target, 1, FM_FocusExr2_readInput);
/* Initial tolerances for the owner's 3x3 single-point banks; confirmed
 * e03b/e044 reads keep the stock callee. */
FM_HOOK_CALL(s54_initialize_s1_pdaf_limits_and_tolerances, read_call_target, 8, FM_FocusExr2_readInput);
FM_HOOK_CALL(s54_initialize_s1_pdaf_limits_and_tolerances, read_call_target, 2, FM_FocusExr2_readInput);
/* e049's stock-only bank is also an executed-read receipt when enabled. */
FM_HOOK_CALL(s54_initialize_s1_pdaf_limits_and_tolerances, read_call_target, 5, FM_FocusExr2_readInput);
FM_HOOK_CALL(s54_initialize_s1_pdaf_limits_and_tolerances, read_call_target, 11, FM_FocusExr2_readInput);
FM_HOOK_CALL(s54_initialize_s1_pdaf_limits_and_tolerances, read_call_target, 12, FM_FocusExr2_readInput);
FM_HOOK_CALL(s54_prepare_auxiliary_pdaf_request, read_call_target, 2, FM_FocusExr2_readInput);
FM_HOOK_CALL(s54u_refresh_parameter_command, read_call_target, 2, FM_FocusExr2_readInput);
/* Some bodies' decision has no fb1c read (the X100T's three reads are e06e,
 * e06f and e04f), so there is no call to take. The hook-phase section holds one
 * entry per hook by index, so the hook is left out here and not after linking. */
#if !FM_AF_DROP_FOLDED_DECIDE_HOOK
FM_HOOK_CALL(s54_decide_s1_hybrid_outcome, read_call_target, 2, FM_FocusExr2_readInput);
#endif
