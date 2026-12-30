/* Shared bound for every S1 drive target the af mod writes.
 *
 * Stock's decision (app/control/af/s1/display_profile_policy.c on the X70)
 * converts its PDAF target to the limits' frame, clamps it to the limits it
 * set for this press, and converts back.
 * A clamped target is driven to the limit, as stock drives its own clamped
 * target; callers decline a target that would not move the lens.
 * This helper applies the same clamp to mod-written command-frame targets.
 *
 * The frame conversion is a fixed offset (or identity); it is measured once
 * as the conversion of 0 and lib/af-math applies it in widened
 * arithmetic, so an out-of-range input cannot wrap the 16-bit stock
 * conversion.
 */
#include "af.h"
#include "fm_focus_af.h"

FM_NATIVE_SETTINGS_SHARED struct af_target_bound_log af_target_bound;

int af_bound_s1_target(int command_target, int direction, int *bounded)
{
    struct FM_FocusAfMeasurement m;
    int result;
    FM_FocusAf_measurement(&m);
    result = af_math_bound_target(command_target, m.far_limit, m.near_limit,
                                  FM_FocusAf_toLimitFrame(0, direction), bounded);
    ++af_target_bound.checks;
    af_target_bound.last_input = command_target;
    if (result == AF_TARGET_REJECTED) ++af_target_bound.rejected;
    else if (result == AF_TARGET_CLAMPED) {
        ++af_target_bound.clamped;
        af_target_bound.last_clamped = *bounded;
    }
    return result;
}
