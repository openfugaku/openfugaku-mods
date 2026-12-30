/* Pure Tier-1 AF-C tuning and AF-area rectangle deadband policy. */
#include "af_tune_policy.h"

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void FM_AfTunePolicy_init(FM_AfTunePolicyState *state, uint32_t flags)
{
    if (!state)
        return;
    state->magic = FM_AFTUNE_POLICY_MAGIC;
    state->version = FM_AFTUNE_POLICY_VERSION;
    state->flags = flags;
    state->rect_deadband_px = FM_AFTUNE_DEFAULT_DEADBAND_PX;
    state->cfg_calls = 0;
    state->cfg_overridden = 0;
    state->cfg_passthrough = 0;
    state->rect_calls = 0;
    state->rect_suppressed = 0;
    state->rect_forwarded = 0;
    state->last_key = 0;
    state->last_value = 0;
}

int FM_AfTunePolicy_lookupConfig(uint32_t flags, uint32_t key, uint32_t *out_value)
{
    uint32_t value = 0;
    if ((flags & FM_AFTUNE_FLAG_PAF60) != 0 && key == 0x10109u) {
        value = 60u;
    } else if ((flags & FM_AFTUNE_FLAG_PAF120) != 0 && key == 0x57d8u) {
        value = 1u;
    } else if ((flags & FM_AFTUNE_FLAG_MOTOR_FULL) != 0 && key == 0x5a61u) {
        value = 0u;
    } else if ((flags & FM_AFTUNE_FLAG_EYE_GRID3X3) != 0 &&
               ((key >= 0x115b0u && key <= 0x115b3u) || (key >= 0x115b6u && key <= 0x115b9u))) {
        value = 100u;
    } else if ((flags & FM_AFTUNE_FLAG_EYE_GRID3X3) != 0 && key == 0x512bu) {
        value = 180u;
    } else if ((flags & FM_AFTUNE_FLAG_EYE_GRID3X3) != 0 && key == 0x512cu) {
        value = 140u;
    } else if ((flags & FM_AFTUNE_FLAG_EYE_GRID3X3) != 0 && key == 0x512du) {
        value = 5u;
    } else if ((flags & FM_AFTUNE_FLAG_EYE_GRID3X3) != 0 && key == 0x5135u) {
        value = 1u;
    } else if ((flags & FM_AFTUNE_FLAG_PAF_CLUSTER) != 0 && key == 0x11571u) {
        value = 8u;
    } else if ((flags & FM_AFTUNE_FLAG_PAF_CLUSTER) != 0 && key == 0x1159eu) {
        value = 30u;
    } else if ((flags & FM_AFTUNE_FLAG_HONEST_BOX) != 0 && key == 0x514au) {
        value = 6u;
    } else if ((flags & FM_AFTUNE_FLAG_HONEST_BOX) != 0 && key == 0x5149u) {
        value = 8u;
    } else {
        return 0;
    }
    if (out_value)
        *out_value = value;
    return 1;
}

int FM_AfTunePolicy_tryOverrideConfigForMode(FM_AfTunePolicyState *state, uint32_t key, int is_movie,
                                             uint32_t *out_value)
{
    if (!state)
        return 0;
    state->cfg_calls++;
    state->last_key = key;
    uint32_t effective_flags = state->flags;
    if (is_movie)
        effective_flags &= ~FM_AFTUNE_FLAG_MOTOR_FULL;
    uint32_t value = 0;
    if (FM_AfTunePolicy_lookupConfig(effective_flags, key, &value)) {
        state->cfg_overridden++;
        state->last_value = value;
        if (out_value)
            *out_value = value;
        return 1;
    }
    state->cfg_passthrough++;
    return 0;
}

int FM_AfTunePolicy_tryOverrideConfig(FM_AfTunePolicyState *state, uint32_t key, uint32_t *out_value)
{
    return FM_AfTunePolicy_tryOverrideConfigForMode(state, key, 0, out_value);
}

uint32_t FM_AfTunePolicy_adjustLossRecoveryByte(FM_AfTunePolicyState *state, uint32_t key,
                                                uint32_t stock_value)
{
    if (!state)
        return stock_value;
    state->cfg_calls++;
    state->last_key = key;
    if ((state->flags & FM_AFTUNE_FLAG_LOSS_RECOVERY) != 0 && key == 0x4ec4u) {
        const uint32_t adjusted = stock_value | 4u;
        state->cfg_overridden++;
        state->last_value = adjusted;
        return adjusted;
    }
    state->cfg_passthrough++;
    return stock_value;
}

int FM_AfTunePolicy_rectsWithinDeadband(const void *a, const void *b, size_t byte_len,
                                        uint32_t deadband_px)
{
    if (!a || !b || byte_len == 0 || (byte_len & 15u) != 0)
        return 0;
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t offset = 0; offset < byte_len; offset += 4u) {
        uint32_t va = read_le32(pa + offset);
        uint32_t vb = read_le32(pb + offset);
        uint32_t diff = va >= vb ? va - vb : vb - va;
        if (diff > deadband_px)
            return 0;
    }
    return 1;
}

int FM_AfTunePolicy_shouldSuppressRectChange(FM_AfTunePolicyState *state, const void *a,
                                             const void *b, size_t byte_len)
{
    if (!state)
        return 0;
    state->rect_calls++;
    if ((state->flags & FM_AFTUNE_FLAG_RECT_DEADBAND) != 0 &&
        FM_AfTunePolicy_rectsWithinDeadband(a, b, byte_len, state->rect_deadband_px)) {
        state->rect_suppressed++;
        return 1;
    }
    state->rect_forwarded++;
    return 0;
}
