#include "api.h"
#include "x70mod.h"
#include "af_math.h"
#include "fm_event.h"
#include "../../include/fm_focus_af.h"
#include "x70_af_inputs.h"
int configuration_read_i8(unsigned int key);
X70_SHARED volatile unsigned int x70_af_force_pd;
FM_EVENT_DEFINE(FM_FocusAfGateAsked);
/* A feature's answer, or the stored value. */
int x70_af_gate_policy(unsigned int key)
{
    int value = 0, answered = 0;
    struct FM_FocusAfGateAsked asked = {key - X70_AF_GATE_FIRST, &value, &answered};
    FM_FocusAfGateAsked_emit(&asked);
    return answered ? value : configuration_read_i8(key);
}
int x70_af_gate_read(unsigned int key)
{
    if (x70_af_force_pd && key - X70_AF_GATE_FIRST < X70_AF_GATE_COUNT)
        return X70_AF_GATE_FORCED;
    return x70_af_gate_policy(key);
}
FM_HOOK_CALL(peak_gate_position_valid, configuration_read_i8, 1, x70_af_gate_read);
