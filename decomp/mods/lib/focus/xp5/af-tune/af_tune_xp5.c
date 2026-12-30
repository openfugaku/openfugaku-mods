/* X-Processor 5 AF-C Tier-1 tuning, AF-area rectangle deadband, and Movie AF-C
 * cadence/standby-glide provider.
 *
 * Hooks all 17 ledger-located stock BL sites through ONE shared 12-byte payload
 * island veneer (FM_FocusAfTuneXp5_hook, dispatched by return address), keeping
 * zero raw firmware addresses and fitting all four lib/focus XP5 providers
 * (defocus-scale, search-box, zone-hold, af-tune) inside xh2-533's 4-veneer
 * (0x30-byte) payload island:
 *   - 13 Tier-1 read_config_byte sites (af-tier1)
 *   - 1 pending-list 0x4ec4 bit-2 loss-recovery read_config_byte site (af-tier1, opt-in)
 *   - 1 memory_compare site in af_move_on_request_ready (af-tier1 rect deadband)
 *   - 1 af_movie_lens_arrived_site in af_movie_area_setup (af-movie-cadence Fix A)
 *   - 1 af_drive_speed_call_site in af_drive_speed_real_distance (af-movie-cadence glide)
 *
 * Because every mod using lib/focus links all focus providers in a profile, both
 * FM_FocusAfTier1Xp5_state and FM_FocusMovieCadenceXp5_state start zeroed
 * (flags == 0 -> full stock passthrough) until their respective feature starts them.
 */
#include <stddef.h>
#include <stdint.h>

#include "x70mod.h"
#include "../../include/fm_focus_af_tier1.h"
#include "../../include/fm_focus_movie_cadence.h"
#include "af_movie_policy.h"
#include "af_tune_policy.h"
#include "fm_payload_hooks.h"

#define FM_XP5_RECORD_MODE_MOVIE 0x2du
/* Whole descriptor +0x1f0 relative to x0 = descriptor + 0xf8 at af_movie_lens_arrived_site. */
#define FM_XP5_DESC_LARGE_MOVE_REL_OFFSET 0xf8u

extern uint8_t read_config_byte(uint64_t key);
extern uintptr_t memory_compare(const void *a, const void *b, uint32_t size);
extern uint32_t af_movie_lens_arrival_test(const void *desc_f8, uint32_t kind);
extern uint32_t af_drive_speed(uint32_t kind, int32_t distance, uint32_t a2, uint32_t a3,
                               uint32_t speed_index);
extern volatile uint8_t movie_recording_state;
extern volatile uint32_t ui_record_mode;

extern const char af_paf60_read_site;
extern const char af_paf120_exposure_read_site;
extern const char af_motor_full_read_site;
extern const char af_paf_cluster_cap_site;
extern const char af_paf_weight_pct_site;
extern const char af_eye_grid_cols_site;
extern const char af_eye_grid_rows_site;
extern const char af_eye_weight_10x_site;
extern const char af_eye_weight_11x_site;
extern const char af_eye_side_hyst_site;
extern const char af_eye_near_avg_site;
extern const char af_honest_box_wide_site;
extern const char af_honest_box_normal_site;
extern const char af_loss_recovery_4ec4_site;
extern const char af_rect_memcmp_site;
extern const char af_movie_lens_arrived_site;
extern const char af_drive_speed_call_site;

struct FM_FocusAfTier1Xp5State {
    FM_AfTunePolicyState policy; /* 0x00..0x2f */
    uint32_t starts;             /* 0x30 */
    uint32_t idles;              /* 0x34 */
};

_Static_assert(sizeof(struct FM_FocusAfTier1Xp5State) == 0x38, "tier1 state layout");
_Static_assert(offsetof(struct FM_FocusAfTier1Xp5State, starts) == 0x30, "tier1 starts offset");

struct FM_FocusMovieCadenceXp5State {
    FM_AfMoviePolicyState policy; /* 0x00..0x2f */
    uint32_t starts;              /* 0x30 */
    uint32_t idles;               /* 0x34 */
};

_Static_assert(sizeof(struct FM_FocusMovieCadenceXp5State) == 0x38, "movie state layout");
_Static_assert(offsetof(struct FM_FocusMovieCadenceXp5State, starts) == 0x30,
               "movie starts offset");

struct FM_FocusAfTier1Xp5State FM_FocusAfTier1Xp5_state;
struct FM_FocusMovieCadenceXp5State FM_FocusMovieCadenceXp5_state;

uintptr_t FM_FocusAfTuneXp5_hook(uintptr_t a0, uintptr_t a1, uint32_t a2, uint32_t a3, uint32_t a4);

__attribute__((noinline)) uintptr_t FM_FocusAfTuneXp5_hook(uintptr_t a0, uintptr_t a1, uint32_t a2,
                                                           uint32_t a3, uint32_t a4)
{
    const uintptr_t ret = (uintptr_t)__builtin_return_address(0);
    if (ret == (uintptr_t)&af_movie_lens_arrived_site + 4u) {
        const uint8_t *desc_f8 = (const uint8_t *)a0;
        const uint32_t kind = (uint32_t)a1;
        const uint32_t large_move =
            *(const volatile uint32_t *)(desc_f8 + FM_XP5_DESC_LARGE_MOVE_REL_OFFSET);
        if (FM_AfMoviePolicy_shouldSkipArrivalInvalidation(
                &FM_FocusMovieCadenceXp5_state.policy, (uint32_t)movie_recording_state, kind,
                large_move))
            return 0u;
        return (uintptr_t)af_movie_lens_arrival_test((const void *)desc_f8, kind);
    }
    if (ret == (uintptr_t)&af_drive_speed_call_site + 4u) {
        const uint32_t kind = FM_AfMoviePolicy_effectiveDriveKind(
            &FM_FocusMovieCadenceXp5_state.policy, ui_record_mode, (uint32_t)a0, a4 & 0xffu);
        return (uintptr_t)af_drive_speed(kind, (int32_t)(int16_t)a1, a2, a3, a4);
    }
    if (ret == (uintptr_t)&af_rect_memcmp_site + 4u) {
        if (FM_AfTunePolicy_shouldSuppressRectChange(&FM_FocusAfTier1Xp5_state.policy,
                                                     (const void *)a0, (const void *)a1,
                                                     (size_t)a2))
            return 0u;
        return memory_compare((const void *)a0, (const void *)a1, a2);
    }
    const uint32_t key = (uint32_t)a0;
    if (ret == (uintptr_t)&af_loss_recovery_4ec4_site + 4u) {
        const uint32_t stock = (uint32_t)read_config_byte((uint64_t)key);
        return (uintptr_t)FM_AfTunePolicy_adjustLossRecoveryByte(&FM_FocusAfTier1Xp5_state.policy,
                                                                 key, stock);
    }
    uint32_t value = 0;
    const int is_movie = (ui_record_mode == FM_XP5_RECORD_MODE_MOVIE);
    if (FM_AfTunePolicy_tryOverrideConfigForMode(&FM_FocusAfTier1Xp5_state.policy, key, is_movie,
                                                 &value))
        return (uintptr_t)value;
    return (uintptr_t)read_config_byte((uint64_t)key);
}

/* All 17 sites share one 12-byte veneer to FM_FocusAfTuneXp5_hook. */
FM_HOOK_BL((uintptr_t)&af_paf60_read_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_paf120_exposure_read_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_motor_full_read_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_paf_cluster_cap_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_paf_weight_pct_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_eye_grid_cols_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_eye_grid_rows_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_eye_weight_10x_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_eye_weight_11x_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_eye_side_hyst_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_eye_near_avg_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_honest_box_wide_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_honest_box_normal_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_loss_recovery_4ec4_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_rect_memcmp_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_movie_lens_arrived_site, FM_FocusAfTuneXp5_hook);
FM_HOOK_BL((uintptr_t)&af_drive_speed_call_site, FM_FocusAfTuneXp5_hook);

int FM_FocusAfTier1_start(uint32_t ticks, const void *services)
{
    (void)ticks;
    FM_AfTunePolicy_init(&FM_FocusAfTier1Xp5_state.policy,
                         services != NULL ? FM_AFTUNE_PRESET_TIER1 : 0u);
    FM_FocusAfTier1Xp5_state.starts++;
    (void)FM_PayloadHooks_install(); /* fm_payload_hooks_result holds the outcome */
    return 0;
}

int FM_FocusAfTier1_event(uint32_t id, uint32_t param, uint32_t ticks)
{
    (void)id;
    (void)param;
    (void)ticks;
    return 0;
}

int FM_FocusAfTier1_idle(uint32_t ticks)
{
    (void)ticks;
    FM_FocusAfTier1Xp5_state.idles++;
    return 0;
}

int FM_FocusMovieCadence_start(uint32_t ticks, const void *services)
{
    (void)ticks;
    FM_AfMoviePolicy_init(&FM_FocusMovieCadenceXp5_state.policy,
                          services != NULL ? FM_AFMOVIE_PRESET_DEFAULT : 0u);
    FM_FocusMovieCadenceXp5_state.starts++;
    (void)FM_PayloadHooks_install();
    return 0;
}

int FM_FocusMovieCadence_event(uint32_t id, uint32_t param, uint32_t ticks)
{
    (void)id;
    (void)param;
    (void)ticks;
    return 0;
}

int FM_FocusMovieCadence_idle(uint32_t ticks)
{
    (void)ticks;
    FM_FocusMovieCadenceXp5_state.idles++;
    return 0;
}
