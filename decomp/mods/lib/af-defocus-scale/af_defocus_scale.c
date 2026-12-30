#include "af_defocus_scale.h"

void FM_AfDefocusScale_init(FM_AfDefocusScaleState *state, uint32_t enabled)
{
    state->magic = FM_AF_DEFOCUS_SCALE_MAGIC;
    state->version = FM_AF_DEFOCUS_SCALE_VERSION;
    state->enabled = enabled ? 1u : 0u;
    state->deadband = FM_AF_DEFOCUS_SCALE_DEFAULT_DEADBAND;
    state->override_scale = FM_AF_DEFOCUS_SCALE_OVERRIDE;
    state->calls = 0u;
    state->bypassed = 0u;
    state->passthrough = 0u;
    state->last_defocus = 0;
    state->last_scale = 0u;
}

uint32_t FM_AfDefocusScale_select(uint32_t enabled, int32_t defocus, int32_t deadband,
                                  uint32_t override_scale, uint32_t stock_scale)
{
    uint32_t scale = stock_scale & 0xffu;
    uint32_t override_pct = override_scale & 0xffu;

    if (deadband < 0)
        deadband = 0;
    if (override_pct == 0u)
        override_pct = FM_AF_DEFOCUS_SCALE_OVERRIDE;

    if (enabled != 0u && (defocus >= deadband || defocus <= -deadband))
        return override_pct;
    return scale;
}

uint32_t FM_AfDefocusScale_apply(FM_AfDefocusScaleState *state, int32_t defocus, uint32_t stock_scale)
{
    int32_t deadband = state->deadband;
    uint32_t out = FM_AfDefocusScale_select(state->enabled, defocus, deadband,
                                            state->override_scale, stock_scale);

    if (deadband < 0)
        deadband = 0;

    state->calls++;
    state->last_defocus = defocus;
    state->last_scale = out;
    if (state->enabled != 0u && (defocus >= deadband || defocus <= -deadband)) {
        state->bypassed++;
    } else {
        state->passthrough++;
    }
    return out;
}
