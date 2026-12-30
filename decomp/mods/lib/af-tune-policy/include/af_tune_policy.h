/* Pure Tier-1 AF-C tuning and AF-area rectangle deadband policy.
 *
 * No firmware addresses, no I/O, no RTOS dependencies. Shared by the X-Processor 5
 * focus provider (lib/focus/xp5/af-tune) and host C tests.
 */
#ifndef FM_AF_TUNE_POLICY_H
#define FM_AF_TUNE_POLICY_H

#include <stddef.h>
#include <stdint.h>

#define FM_AFTUNE_POLICY_MAGIC 0x41543531u /* "AT51" */
#define FM_AFTUNE_POLICY_VERSION 1u
#define FM_AFTUNE_DEFAULT_DEADBAND_PX 12u

/* Feature flags aligned with af-tune / af-presets bit positions. */
#define FM_AFTUNE_FLAG_PAF60         (1u << 11) /* 0x10109 -> 60 */
#define FM_AFTUNE_FLAG_PAF120        (1u << 12) /* 0x57d8 -> 1 (narrowed exposure window only) */
#define FM_AFTUNE_FLAG_MOTOR_FULL    (1u << 13) /* 0x5a61 -> 0 */
#define FM_AFTUNE_FLAG_EYE_GRID3X3   (1u << 14) /* 0x115b0..b3, 0x115b6..b9, 0x512b..d, 0x5135 */
#define FM_AFTUNE_FLAG_PAF_CLUSTER   (1u << 16) /* 0x11571 -> 8, 0x1159e -> 30 */
#define FM_AFTUNE_FLAG_HONEST_BOX    (1u << 18) /* 0x514a -> 6, 0x5149 -> 8 */
#define FM_AFTUNE_FLAG_RECT_DEADBAND (1u << 19) /* suppress <= deadband_px AF area rect jitter */
/* Opt-in only (not in default presets: camera A/B showed 0x4ec4=7 doubles sine RMSE). */
#define FM_AFTUNE_FLAG_LOSS_RECOVERY (1u << 20) /* 0x4ec4 |= 4 at pending-list scan */

#define FM_AFTUNE_PRESET_ACTION                                                                    \
    (FM_AFTUNE_FLAG_PAF120 | FM_AFTUNE_FLAG_MOTOR_FULL | FM_AFTUNE_FLAG_PAF_CLUSTER |              \
     FM_AFTUNE_FLAG_RECT_DEADBAND)
#define FM_AFTUNE_PRESET_PORTRAIT                                                                  \
    (FM_AFTUNE_FLAG_EYE_GRID3X3 | FM_AFTUNE_FLAG_HONEST_BOX | FM_AFTUNE_FLAG_PAF_CLUSTER |         \
     FM_AFTUNE_FLAG_RECT_DEADBAND)
#define FM_AFTUNE_PRESET_TIER1                                                                     \
    (FM_AFTUNE_FLAG_PAF60 | FM_AFTUNE_PRESET_ACTION | FM_AFTUNE_PRESET_PORTRAIT)

typedef struct FM_AfTunePolicyState {
    uint32_t magic;            /* 0x00: FM_AFTUNE_POLICY_MAGIC */
    uint32_t version;          /* 0x04: FM_AFTUNE_POLICY_VERSION */
    uint32_t flags;            /* 0x08: active FM_AFTUNE_FLAG_* mask (0 = full passthrough) */
    uint32_t rect_deadband_px; /* 0x0c: max per-coordinate diff (px) treated as unchanged */
    uint32_t cfg_calls;        /* 0x10: total config-read hook calls */
    uint32_t cfg_overridden;   /* 0x14: config reads answered by policy override */
    uint32_t cfg_passthrough;  /* 0x18: config reads forwarded to stock */
    uint32_t rect_calls;       /* 0x1c: total rect-compare hook calls */
    uint32_t rect_suppressed;  /* 0x20: rect comparisons suppressed as jitter */
    uint32_t rect_forwarded;   /* 0x24: rect comparisons forwarded to stock */
    uint32_t last_key;         /* 0x28: most recent config key */
    uint32_t last_value;       /* 0x2c: most recent overridden config value */
} FM_AfTunePolicyState;

_Static_assert(sizeof(FM_AfTunePolicyState) == 0x30, "FM_AfTunePolicyState size");
_Static_assert(offsetof(FM_AfTunePolicyState, flags) == 0x08, "flags offset");
_Static_assert(offsetof(FM_AfTunePolicyState, rect_deadband_px) == 0x0c, "deadband offset");

/* Initialize state with `flags` and default 12 px rectangle deadband. */
void FM_AfTunePolicy_init(FM_AfTunePolicyState *state, uint32_t flags);

/* Pure lookup: returns 1 and writes *out_value if `flags` overrides `key`, else returns 0. */
int FM_AfTunePolicy_lookupConfig(uint32_t flags, uint32_t key, uint32_t *out_value);

/* Stateful config-read decision: updates counters; returns 1 with *out_value on override,
 * or 0 when the caller must call stock read_config_byte(key). When `is_movie != 0`, MOTOR_FULL
 * (0x5a61) passes through to stock so movie AF stays smooth instead of snapping like stills. */
int FM_AfTunePolicy_tryOverrideConfigForMode(FM_AfTunePolicyState *state, uint32_t key, int is_movie,
                                             uint32_t *out_value);

/* Convenience wrapper for still mode (`is_movie == 0`). */
int FM_AfTunePolicy_tryOverrideConfig(FM_AfTunePolicyState *state, uint32_t key, uint32_t *out_value);

/* Pending-list scan key 0x4ec4 adjustment: sets bit 2 (0x04) while preserving every other stock bit
 * when FM_AFTUNE_FLAG_LOSS_RECOVERY is active, else returns `stock_value` unchanged. */
uint32_t FM_AfTunePolicy_adjustLossRecoveryByte(FM_AfTunePolicyState *state, uint32_t key,
                                                uint32_t stock_value);

/* Pure rectangle deadband comparison: returns 1 if `a` and `b` represent one or more 16-byte
 * little-endian 4-u32 rectangles whose coordinates all differ by at most `deadband_px`, else 0. */
int FM_AfTunePolicy_rectsWithinDeadband(const void *a, const void *b, size_t byte_len,
                                        uint32_t deadband_px);

/* Stateful rectangle deadband check: updates counters; returns 1 if the comparison should
 * short-circuit to 0 (equal), or 0 when the caller must call stock memory_compare(a, b, byte_len). */
int FM_AfTunePolicy_shouldSuppressRectChange(FM_AfTunePolicyState *state, const void *a,
                                             const void *b, size_t byte_len);

#endif /* FM_AF_TUNE_POLICY_H */
