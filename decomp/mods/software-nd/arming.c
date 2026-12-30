#include "arming.h"

static int fail(struct software_nd_arming *state, int status)
{
    state->error=status;
    state->phase=ND_ARM_ERROR;
    return status;
}
int software_nd_arm_half(struct software_nd_arming *state, unsigned int generation)
{
    if (!state || !generation) return -22;
    if (state->phase!=ND_ARM_IDLE) return -16;
    state->phase=ND_ARM_HALF;
    state->generation=generation;
    state->half_token=state->settings_token=0;
    state->half_down=1;
    state->full_requested=0;
    state->error=0;
    return 0;
}
int software_nd_arm_requested(struct software_nd_arming *state, unsigned int token, int status)
{
    if (!state) return -22;
    if (state->phase!=ND_ARM_HALF || state->half_token) return ND_ARM_WAIT;
    if (status) return fail(state,status<0 ? status : -5);
    if ((token>>16)!=0x20b) return fail(state,-22);
    state->half_token=token;
    return ND_ARM_WAIT;
}
int software_nd_arm_completed(struct software_nd_arming *state, unsigned int token, unsigned int generation)
{
    if (!state) return -22;
    if (state->phase!=ND_ARM_HALF || !state->half_token || token!=state->half_token) return ND_ARM_WAIT;
    if (generation!=state->generation) return fail(state,-116);
    state->phase=ND_ARM_LOCK;
    return ND_ARM_PUBLISH_LOCK;
}
int software_nd_arm_meter(struct software_nd_arming *state)
{
    if(!state || state->phase!=ND_ARM_LOCK || state->settings_token)return -22;
    state->phase=ND_ARM_METER;return 0;
}
int software_nd_arm_metered(struct software_nd_arming *state,unsigned int generation,int status)
{
    if(!state)return -22;
    if(state->phase!=ND_ARM_METER && state->phase!=ND_ARM_CANCEL_METER)return ND_ARM_WAIT;
    if(generation!=state->generation)status=-116;
    if(status || state->phase==ND_ARM_CANCEL_METER) {
        state->error=status;state->full_requested=0;
        state->phase=ND_ARM_RESTORE;state->settings_token=0;
        return ND_ARM_PUBLISH_RESTORE;
    }
    state->phase=ND_ARM_LOCK;return ND_ARM_PUBLISH_LOCK;
}
int software_nd_arm_full(struct software_nd_arming *state)
{
    if (!state) return -22;
    if (state->phase!=ND_ARM_HALF && state->phase!=ND_ARM_LOCK && state->phase!=ND_ARM_READY && state->phase!=ND_ARM_METER)
        return ND_ARM_WAIT;
    state->full_requested=1;
    if (state->phase!=ND_ARM_READY) return ND_ARM_WAIT;
    state->phase=ND_ARM_CAPTURE;
    return ND_ARM_START;
}
int software_nd_arm_restore(struct software_nd_arming *state)
{
    if (!state) return -22;
    if(state->phase==ND_ARM_METER || state->phase==ND_ARM_CANCEL_METER) {
        state->phase=ND_ARM_CANCEL_METER;return ND_ARM_WAIT;
    }
    if ((state->phase==ND_ARM_LOCK || state->phase==ND_ARM_CANCEL_LOCK) && state->settings_token) {
        state->phase=ND_ARM_CANCEL_LOCK;
        return ND_ARM_WAIT;
    }
    state->phase=ND_ARM_RESTORE;
    state->settings_token=0;
    return ND_ARM_PUBLISH_RESTORE;
}
int software_nd_arm_release(struct software_nd_arming *state)
{
    if (!state) return -22;
    state->half_down=0;
    if (state->full_requested || state->phase==ND_ARM_CAPTURE || state->phase==ND_ARM_IDLE ||
        state->phase==ND_ARM_RESTORE) return ND_ARM_WAIT;
    return software_nd_arm_restore(state);
}
int software_nd_arm_settings_requested(struct software_nd_arming *state, unsigned int token, int status)
{
    if (!state) return -22;
    if (state->phase!=ND_ARM_LOCK && state->phase!=ND_ARM_RESTORE) return ND_ARM_WAIT;
    if (status) return fail(state,status<0 ? status : -5);
    if ((token>>16)!=0x20d || state->settings_token) return fail(state,-22);
    state->settings_token=token;
    return ND_ARM_WAIT;
}
int software_nd_arm_settings_completed(struct software_nd_arming *state, unsigned int token, unsigned int generation)
{
    if (!state) return -22;
    if ((state->phase!=ND_ARM_LOCK && state->phase!=ND_ARM_RESTORE && state->phase!=ND_ARM_CANCEL_LOCK) ||
        !state->settings_token || token!=state->settings_token) return ND_ARM_WAIT;
    if (state->phase==ND_ARM_CANCEL_LOCK) {
        state->phase=ND_ARM_RESTORE;
        state->settings_token=0;
        return ND_ARM_PUBLISH_RESTORE;
    }
    if (state->phase==ND_ARM_RESTORE) {
        state->phase=ND_ARM_IDLE;
        state->settings_token=0;
        return ND_ARM_RESTORED;
    }
    if (generation!=state->generation) return fail(state,-116);
    state->phase=ND_ARM_READY;
    if (!state->full_requested) return ND_ARM_WAIT;
    state->phase=ND_ARM_CAPTURE;
    return ND_ARM_START;
}
int software_nd_arm_invalidate(struct software_nd_arming *state)
{
    if (!state) return -22;
    if (state->phase==ND_ARM_IDLE || state->phase==ND_ARM_RESTORE) return ND_ARM_WAIT;
    state->error=-116;
    return software_nd_arm_restore(state);
}
