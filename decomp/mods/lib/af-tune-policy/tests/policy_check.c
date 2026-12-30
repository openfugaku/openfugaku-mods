/* Host C tests for the pure Tier-1 AF-C tuning and rect deadband policy. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "af_tune_policy.h"

static void test_config_overrides_and_passthrough(void)
{
    FM_AfTunePolicyState s;
    uint32_t val = 0xDEADBEEFu;

    /* Disabled: everything passes through. */
    FM_AfTunePolicy_init(&s, 0u);
    assert(s.magic == FM_AFTUNE_POLICY_MAGIC);
    assert(s.version == FM_AFTUNE_POLICY_VERSION);
    assert(s.rect_deadband_px == FM_AFTUNE_DEFAULT_DEADBAND_PX);
    const uint32_t all_keys[] = {
        0x10109u, 0x57d8u, 0x5a61u, 0x11571u, 0x1159eu, 0x512bu, 0x512cu, 0x512du, 0x5135u,
        0x5149u,  0x514au, 0x115b0u, 0x115b3u, 0x115b6u, 0x115b9u, 0x115b4u, 0x115b5u, 0x519fu,
    };
    for (size_t i = 0; i < sizeof(all_keys) / sizeof(all_keys[0]); ++i) {
        assert(FM_AfTunePolicy_tryOverrideConfig(&s, all_keys[i], &val) == 0);
    }
    assert(s.cfg_calls == sizeof(all_keys) / sizeof(all_keys[0]));
    assert(s.cfg_overridden == 0u);
    assert(s.cfg_passthrough == s.cfg_calls);

    /* Full Tier-1 preset: verify every overridden key and untouched neighbor keys. */
    FM_AfTunePolicy_init(&s, FM_AFTUNE_PRESET_TIER1);
    struct {
        uint32_t key;
        uint32_t want;
    } expected[] = {
        {0x10109u, 60u},  {0x57d8u, 1u},    {0x5a61u, 0u},    {0x11571u, 8u},   {0x1159eu, 30u},
        {0x512bu, 180u},  {0x512cu, 140u},  {0x512du, 5u},    {0x5135u, 1u},    {0x514au, 6u},
        {0x5149u, 8u},    {0x115b0u, 100u}, {0x115b1u, 100u}, {0x115b2u, 100u}, {0x115b3u, 100u},
        {0x115b6u, 100u}, {0x115b7u, 100u}, {0x115b8u, 100u}, {0x115b9u, 100u},
    };
    for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i) {
        val = 999u;
        assert(FM_AfTunePolicy_tryOverrideConfig(&s, expected[i].key, &val) == 1);
        assert(val == expected[i].want);
        assert(s.last_key == expected[i].key);
        assert(s.last_value == expected[i].want);
    }
    const uint32_t untouched[] = {
        0x115aeu, 0x115afu, 0x115b4u, 0x115b5u, 0x115bau, 0x11542u, 0x519fu, 0x0u, 0x5148u, 0x514bu,
    };
    for (size_t i = 0; i < sizeof(untouched) / sizeof(untouched[0]); ++i) {
        assert(FM_AfTunePolicy_tryOverrideConfig(&s, untouched[i], &val) == 0);
    }
    assert(s.cfg_overridden == sizeof(expected) / sizeof(expected[0]));
    assert(s.cfg_passthrough == sizeof(untouched) / sizeof(untouched[0]));
    assert(s.cfg_calls == s.cfg_overridden + s.cfg_passthrough);

    /* Individual flag isolation (ACTION leaves PORTRAIT & PAF60 stock). */
    assert(FM_AfTunePolicy_lookupConfig(FM_AFTUNE_PRESET_ACTION, 0x57d8u, &val) == 1 && val == 1u);
    assert(FM_AfTunePolicy_lookupConfig(FM_AFTUNE_PRESET_ACTION, 0x10109u, &val) == 0);
    assert(FM_AfTunePolicy_lookupConfig(FM_AFTUNE_PRESET_ACTION, 0x514au, &val) == 0);
    assert(FM_AfTunePolicy_lookupConfig(FM_AFTUNE_PRESET_PORTRAIT, 0x514au, &val) == 1 && val == 6u);
    assert(FM_AfTunePolicy_lookupConfig(FM_AFTUNE_PRESET_PORTRAIT, 0x57d8u, &val) == 0);
}

static void test_rect_deadband(void)
{
    FM_AfTunePolicyState s;
    const uint32_t base[8] = {100u, 200u, 300u, 400u, 500u, 600u, 700u, 800u};
    const uint32_t jitter_12[8] = {112u, 188u, 312u, 388u, 488u, 612u, 700u, 795u};
    const uint32_t move_13[8] = {100u, 200u, 300u, 400u, 500u, 613u, 700u, 800u};

    /* Disabled -> never suppresses even identical rects. */
    FM_AfTunePolicy_init(&s, 0u);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, base, 16u) == 0);
    assert(s.rect_calls == 1u && s.rect_suppressed == 0u && s.rect_forwarded == 1u);

    /* Enabled: <= 12 px suppressed for 1 or 2 rects; 13 px forwarded; bad sizes forwarded. */
    FM_AfTunePolicy_init(&s, FM_AFTUNE_FLAG_RECT_DEADBAND);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, jitter_12, 16u) == 1);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, jitter_12, 32u) == 1);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, move_13, 32u) == 0);
    /* First rect alone is within 12 px even though second rect moved 13 px. */
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, move_13, 16u) == 1);
    /* Invalid lengths (0 or not multiple of 16) and NULL pointers fall back to stock. */
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, base, 0u) == 0);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, base, base, 12u) == 0);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, NULL, base, 16u) == 0);

    /* Unaligned byte buffers work cleanly without UB. */
    uint8_t buf_a[20];
    uint8_t buf_b[20];
    memset(buf_a, 0, sizeof(buf_a));
    memset(buf_b, 0, sizeof(buf_b));
    memcpy(buf_a + 1, base, 16u);
    memcpy(buf_b + 3, jitter_12, 16u);
    assert(FM_AfTunePolicy_shouldSuppressRectChange(&s, buf_a + 1, buf_b + 3, 16u) == 1);
    assert(s.rect_suppressed == 4u && s.rect_forwarded == 4u && s.rect_calls == 8u);
}

static void test_movie_guard_and_loss_recovery(void)
{
    FM_AfTunePolicyState s;
    uint32_t val = 99u;

    /* Movie mode suppresses MOTOR_FULL (0x5a61) while preserving stills behavior. */
    FM_AfTunePolicy_init(&s, FM_AFTUNE_PRESET_TIER1);
    assert(FM_AfTunePolicy_tryOverrideConfigForMode(&s, 0x5a61u, 1, &val) == 0);
    assert(FM_AfTunePolicy_tryOverrideConfigForMode(&s, 0x5a61u, 0, &val) == 1 && val == 0u);
    /* Other keys like PAF_CLUSTER still override in movie mode. */
    assert(FM_AfTunePolicy_tryOverrideConfigForMode(&s, 0x11571u, 1, &val) == 1 && val == 8u);

    /* Default Tier-1 preset leaves 0x4ec4 untouched (opt-in only). */
    assert(FM_AfTunePolicy_adjustLossRecoveryByte(&s, 0x4ec4u, 0x03u) == 0x03u);
    assert(s.cfg_overridden == 2u && s.cfg_passthrough == 2u);

    /* Explicit opt-in sets ONLY bit 2 on key 0x4ec4, preserving all other stock bits. */
    FM_AfTunePolicy_init(&s, FM_AFTUNE_FLAG_LOSS_RECOVERY);
    assert(FM_AfTunePolicy_adjustLossRecoveryByte(&s, 0x4ec4u, 0x03u) == 0x07u);
    assert(FM_AfTunePolicy_adjustLossRecoveryByte(&s, 0x4ec4u, 0x13u) == 0x17u);
    assert(FM_AfTunePolicy_adjustLossRecoveryByte(&s, 0x4ec4u, 0x04u) == 0x04u);
    assert(FM_AfTunePolicy_adjustLossRecoveryByte(&s, 0x5a61u, 0x03u) == 0x03u);
    assert(s.cfg_overridden == 3u && s.cfg_passthrough == 1u);

    /* Disabled -> untouched passthrough. */
    FM_AfTunePolicy_init(&s, 0u);
    assert(FM_AfTunePolicy_adjustLossRecoveryByte(&s, 0x4ec4u, 0x03u) == 0x03u);
    assert(s.cfg_overridden == 0u && s.cfg_passthrough == 1u);
}

int main(void)
{
    test_config_overrides_and_passthrough();
    test_rect_deadband();
    test_movie_guard_and_loss_recovery();
    printf("af_tune_policy: OK\n");
    return 0;
}
