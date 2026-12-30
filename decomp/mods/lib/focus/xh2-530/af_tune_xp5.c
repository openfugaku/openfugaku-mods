/* X-H2 5.30 AF-C unified tuning and stock-bugfix payload (xh2_payload.h).
 *
 * Installs seven runtime-toggleable late hooks (trampolines at 0x03196840..0x031968af,
 * clear of motion-gate, ident, flow-probe, and window-hold). Starts with flags == 0
 * (pure stock pass-through) so USB reload/unload via xh2_reload.py stays safe until
 * the host writes FM_afTune.flags.
 *
 * Bitmask flags (FM_afTune.flags, u32 at offset 0x00):
 *   bit 0 (0x01) FM_AFTUNE_RECT_DEADBAND : Dead-banded rect compare at 0x030b0fa0 (keeps 30 Hz fast path)
 *   bit 1 (0x02) FM_AFTUNE_FIRST_RATE    : Zero +0xa70/+0xa58/+0xa5c on first measured record after phase 4 (State 4)
 *   bit 2 (0x04) FM_AFTUNE_HALF_LEAD     : Halve predictor correction +0xa58/+0xa5c (State 5, with bit 1)
 *   bit 3 (0x08) FM_AFTUNE_BACKLASH_A6D  : Halve Phase-1 correction when backlash-contamination flag +0xa6d == 1
 *   bit 4 (0x10) FM_AFTUNE_A6D_ZERO      : With bit 3, zero +0xa58/+0xa5c instead of halving when +0xa6d == 1
 *   bit 5 (0x20) FM_AFTUNE_DEFOCUS_519F  : Bypass 50% defocus halving (key 0x519f) when |defocus| >= 4,
 *                                          at both reads in af_result_compute_measured_target
 *                                          (first attempt 0x03159094, retry 0x0315941c)
 *   bit 6 (0x40) FM_AFTUNE_DEMOTE_P4     : Restore full defocus (0x0314d6a0) on Phase-4 demotion at 0x0315945c
 *   bit 7 (0x80) FM_AFTUNE_PASS2_LOOKUP  : Fix 0x0316ff04 Pass-2 lookup to read slot_type [x1,#0] instead of [x5]
 *   bit 8 (0x100) FM_AFTUNE_PREPASS_CENTER: Rescue grid center before corner area[0] in af_phase_prepass post_mode==1
 *   bit 9 (0x200) FM_AFTUNE_REBUILD_LIST : Rebuild area_priority_list when grid_cols/grid_rows/subject_kind change
 *   bit 10 (0x400) FM_AFTUNE_ADAPTIVE_LEAD: With bit 2, halve lead only when |rate| < 25 steps/s (keeps fast-approach lead)
 *   bit 11 (0x800) FM_AFTUNE_PAF60        : Return 60 from read_config_byte(0x10109) at 0x0314b2dc (d50=1, 60 Hz PAF)
 *   bit 12 (0x1000) FM_AFTUNE_PAF120      : Return 1 from read_config_byte(0x57d8) in af_capture_exposure_window
 *                                           (0x0314b1d8) so PAF uses live-view Tv/Sv without slowing to 30 Hz.
 *                                           Must NOT override 0x031415b4 (af_capture_timing_solve) or 0x0306ef34
 *                                           (0x0306ef0c), where 0x57d8==1 forces factory fixed calibration
 *                                           Tv/Sv/Av (0x57da/0x57dc/0x57d9) and darkens live-view LCD metering.
 *   bit 13 (0x2000) FM_AFTUNE_MOTOR_FULL  : Return 0 from read_config_byte(0x5a61) at 0x030226b4 (full AF-S motor speed in AF-C)
 *   bit 14 (0x4000) FM_AFTUNE_EYE_GRID3X3 : Cap close-portrait face grid to 3x3 (0x115b0..b9) & boost Eye-AF weights (0x512b..5135)
 *   bit 15 (0x8000) FM_AFTUNE_HOLD_REJ2   : Fix a6c==3/4 Tracking Sensitivity hold lockups & hold (phase 5) on target_reject>=2
 *   bit 16 (0x10000) FM_AFTUNE_PAF_CLUSTER: Raise PAF cluster_cap (0x11571: 4->8) & weight_pct_max (0x1159e: 25->30)
 *   bit 17 (0x20000) FM_AFTUNE_TRACK_CHAIN: Fix merge slot records[6] (+0xd8), guard 0xff OOB relink, store frame-0 index h
 *   bit 18 (0x40000) FM_AFTUNE_HONEST_BOX : Tighten green AF-box defocus threshold (0x514a: 50->6, 0x5149: 160->8)
 *
 * When booted untethered from SD card (services != NULL), FM_afTuneStart
 * automatically enables FM_AFTUNE_UNTETHERED_DEFAULT (0x38FEF). When loaded over
 * USB by xh2_reload.py (services == NULL), flags stays 0 (pure stock).
 */
#include "af_defocus_scale.h"
#include "af_motion_gate.h"
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef unsigned long u64;
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

#define RECORD_COUNTER 0x046514aeul

/* Pinned stock hook sites and their exact stock instruction words (xh2-530). */
#define SITE_RECT_MEMCMP   0x030b0fa0ul
#define OLD_RECT_MEMCMP    0x97923020u /* bl 0x0153d020 (memory_compare) */

#define SITE_PREDICT       0x031587b0ul
#define OLD_PREDICT        0x97fffd56u /* bl 0x03157d08 (af_result_predict_lens_drive) */

#define SITE_DEFOCUS_519F  0x0315941cul
#define OLD_DEFOCUS_519F   0x978d072cu /* bl 0x0149b0cc (read_config_byte), retry after a failed prediction */

#define SITE_DEFOCUS_519F_FIRST 0x03159094ul
#define OLD_DEFOCUS_519F_FIRST  0x978d080eu /* bl 0x0149b0cc (read_config_byte), first attempt */

#define SITE_DEMOTE_P4     0x0315945cul
#define OLD_DEMOTE_P4      0x17ffff90u /* b 0x0315929c */

#define SITE_PASS2_LOOKUP  0x0316ff04ul
#define OLD_PASS2_LOOKUP   0x394000a4u /* ldrb w4, [x5] */

#define SITE_PREPASS       0x0313976cul
#define OLD_PREPASS        0x91007262u /* add x2, x19, #0x1c */

#define SITE_REBUILD_LIST  0x03157ce8ul
#define OLD_REBUILD_LIST   0x39694a82u /* ldrb w2, [x20, #0xa52] */

#define SITE_PAF60_10109   0x0314b2dcul
#define OLD_PAF60_10109    0x978d3f7cu /* bl 0x0149b0cc (read_config_byte(0x10109)) */

#define SITE_PAF120_57D8   0x0314b1d8ul
#define OLD_PAF120_57D8    0x978d3fbdu /* bl 0x0149b0cc (read_config_byte(0x57d8)), af_capture_exposure_window */

#define SITE_MOTOR_5A61    0x030226b4ul
#define OLD_MOTOR_5A61     0x9791e286u /* bl 0x0149b0cc (read_config_byte(0x5a61)) */

#define SITE_GRID_COLS     0x03024130ul
#define OLD_GRID_COLS      0x9791dbe7u /* bl 0x0149b0cc (read_config_byte(0x115b4..9)) */

#define SITE_GRID_ROWS     0x03024168ul
#define OLD_GRID_ROWS      0x9791dbd9u /* bl 0x0149b0cc (read_config_byte(0x115ae..3)) */

#define SITE_EYE_512B      0x0315657cul
#define OLD_EYE_512B       0x978d12d4u /* bl 0x0149b0cc (read_config_byte(0x512b)) */

#define SITE_EYE_512C      0x03156590ul
#define OLD_EYE_512C       0x978d12cfu /* bl 0x0149b0cc (read_config_byte(0x512c)) */

#define SITE_EYE_512D      0x0315659cul
#define OLD_EYE_512D       0x978d12ccu /* bl 0x0149b0cc (read_config_byte(0x512d)) */

#define SITE_EYE_5135      0x031565f0ul
#define OLD_EYE_5135       0x978d12b7u /* bl 0x0149b0cc (read_config_byte(0x5135)) */

#define SITE_PAF_CAP_11571 0x0313fa30ul
#define OLD_PAF_CAP_11571  0x978d6da7u /* bl 0x0149b0cc (read_config_byte(0x11571)) */

#define SITE_PAF_WT_1159E  0x0313f9b0ul
#define OLD_PAF_WT_1159E   0x978d6dc7u /* bl 0x0149b0cc (read_config_byte(0x1159e)) */

#define SITE_HONEST_514A   0x03152aacul
#define OLD_HONEST_514A    0x978d2188u /* bl 0x0149b0cc (read_config_byte(0x514a)) */

#define SITE_HONEST_5149   0x03152bb4ul
#define OLD_HONEST_5149    0x978d2146u /* bl 0x0149b0cc (read_config_byte(0x5149)) */

#define SITE_HOLD_UNLOCK   0x0315a948ul
#define OLD_HOLD_UNLOCK    0x396abe80u /* ldrb w0, [x20, #0xaaf] */

#define SITE_HOLD_BREAKOUT 0x0315b4a8ul
#define OLD_HOLD_BREAKOUT  0x6b1802dfu /* cmp w22, w24 */

#define SITE_REJ2_HOLD     0x0315a164ul
#define OLD_REJ2_HOLD      0x396aa261u /* ldrb w1, [x19, #0xaa8] */

#define SITE_TRACK_SLOT6   0x03172d6cul
#define OLD_TRACK_SLOT6    0x91006021u /* add x1, x1, #0x18 */

#define SITE_TRACK_OOB     0x031738b4ul
#define OLD_TRACK_OOB      0x9b0a7c42u /* mul x2, x2, x10 */

#define SITE_TRACK_NEXT    0x031738e8ul
#define OLD_TRACK_NEXT     0x3942a3e2u /* ldrb w2, [sp, #0xa8] */

#define SITE_SLEW_FINALIZE 0x03154d94ul
#define OLD_SLEW_FINALIZE  0x97ffff97u /* bl 0x03154bf0 (af_target_slew_limit) */

#define SITE_SLEW_BUSY     0x03159938ul
#define OLD_SLEW_BUSY      0x97ffecaeu /* bl 0x03154bf0 (af_target_slew_limit) */

#define SITE_ASSOC_DEPTH_1  0x03172290ul
#define OLD_ASSOC_DEPTH_1   0x978ca38fu /* bl 0x0149b0cc (read_config_byte(0x209ee)) */

#define SITE_ASSOC_DEPTH_2  0x031722d4ul
#define OLD_ASSOC_DEPTH_2   0x978ca37eu /* bl 0x0149b0cc (read_config_byte(0x209ee)) */

#define SITE_ASSOC_DEPTH_3  0x031727f4ul
#define OLD_ASSOC_DEPTH_3   0x978ca236u /* bl 0x0149b0cc (read_config_byte(0x209ee)) */

#define SITE_ASSOC_DEPTH_4  0x03172830ul
#define OLD_ASSOC_DEPTH_4   0x978ca227u /* bl 0x0149b0cc (read_config_byte(0x209ee)) */

#define SITE_EYE_HYST_209E8 0x03173af4ul
#define OLD_EYE_HYST_209E8  0x978c9d76u /* bl 0x0149b0cc (read_config_byte(0x209e8)) */

#define SITE_WAIT_TIMEOUT   0x03173f64ul
#define OLD_WAIT_TIMEOUT    0x978c9c5fu /* bl 0x0149b0e0 (read_config_halfword(af_wait_timeout_keys)) */

#define SITE_WAIT_SCALE_W   0x03173fbcul
#define OLD_WAIT_SCALE_W    0x978c9c49u /* bl 0x0149b0e0 (read_config_halfword(af_wait_scale_keys W)) */

#define SITE_WAIT_SCALE_H   0x03173fe0ul
#define OLD_WAIT_SCALE_H    0x978c9c40u /* bl 0x0149b0e0 (read_config_halfword(af_wait_scale_keys H)) */

#define SITE_SELECT_TARGET    0x03174afcul
#define OLD_SELECT_TARGET     0x97fffa22u /* bl 0x03173384 (af_group_select_target) */

#define SITE_SLOT_MODE_MAP    0x0316f360ul
#define OLD_SLOT_MODE_MAP     0x7100241fu /* cmp w0, #9 (slot -> priority-mode map) */

#define SITE_SUBJECT_CONVERT  0x01337778ul
#define OLD_SUBJECT_CONVERT   0xd37b7c05u /* ubfiz x5, x0, #5, #0x20 (subject mask converter) */

#define SITE_SUBJECT_CONTAINS 0x01337934ul
#define OLD_SUBJECT_CONTAINS  0xd37b7c04u /* ubfiz x4, x0, #5, #0x20 (subject table membership) */

#define SITE_VALMAP_1         0x012e67bcul
#define OLD_VALMAP_1          0xf8605885u /* ldr x5, [x4, w0, uxtw #3] */

#define SITE_VALMAP_2         0x02a02398ul
#define OLD_VALMAP_2          0xf873d816u /* ldr x22, [x0, w19, sxtw #3] */

#define SITE_VALMAP_3         0x02a0251cul
#define OLD_VALMAP_3          0xf873d81cu /* ldr x28, [x0, w19, sxtw #3] */

#define SITE_VALMAP_4         0x02a02630ul
#define OLD_VALMAP_4          0xf8617815u /* ldr x21, [x0, x1, lsl #3] */

#define SITE_VALMAP_5         0x02bf0340ul
#define OLD_VALMAP_5          0xf8605821u /* ldr x1, [x1, w0, uxtw #3] */

#define FM_TUNE_SITES        46u
#define FM_TUNE_EXT_SLOT     8u
#define FM_TUNE_EXT2_SLOT    45u
#define TRAMPOLINE_BASE      0x03196840ul /* slots 0..7   (0x03196840..0x031968bf) */
#define TRAMPOLINE_EXT_BASE  0x03196af0ul /* slots 8..44  (0x03196af0..0x03196d3f, after menu slots) */
#define TRAMPOLINE_EXT2_BASE 0x031968c0ul /* slot  45     (0x031968c0..0x031968cf, before the DV720 slots) */

/* The stock value map 0x01bd5ab8 has one pointer per stock setting, IDs 0..0xd69
 * (bounded by `cmp w0,#0xd69` in 0x012e67ac). FUJIMOD menu settings use IDs above it. */
#define XH2_VALUE_MAP_ENTRIES 0xd6a
#define FM_TUNE_STR_(x) #x
#define FM_TUNE_STR(x) FM_TUNE_STR_(x)
#define TRAMPOLINE_SIZE      16ul
#define TRAMPOLINE_LDR_X16   0x58000050u
#define TRAMPOLINE_BR_X16    0xd61f0200u

/* Feature bitmask flags. */
#define FM_AFTUNE_RECT_DEADBAND  (1u << 0)
#define FM_AFTUNE_FIRST_RATE     (1u << 1)
#define FM_AFTUNE_HALF_LEAD      (1u << 2)
#define FM_AFTUNE_BACKLASH_A6D   (1u << 3)
#define FM_AFTUNE_A6D_ZERO       (1u << 4)
#define FM_AFTUNE_DEFOCUS_519F   (1u << 5)
#define FM_AFTUNE_DEMOTE_P4      (1u << 6)
#define FM_AFTUNE_PASS2_LOOKUP   (1u << 7)
#define FM_AFTUNE_PREPASS_CENTER (1u << 8)
#define FM_AFTUNE_REBUILD_LIST   (1u << 9)
#define FM_AFTUNE_ADAPTIVE_LEAD  (1u << 10)
#define FM_AFTUNE_PAF60          (1u << 11)
#define FM_AFTUNE_PAF120         (1u << 12)
#define FM_AFTUNE_MOTOR_FULL     (1u << 13)
#define FM_AFTUNE_EYE_GRID3X3    (1u << 14)
#define FM_AFTUNE_HOLD_REJ2      (1u << 15)
#define FM_AFTUNE_PAF_CLUSTER    (1u << 16)
#define FM_AFTUNE_TRACK_CHAIN    (1u << 17)
#define FM_AFTUNE_HONEST_BOX     (1u << 18)
#define FM_AFTUNE_REV_HYST       (1u << 19)
#define FM_AFTUNE_SCURVE_RACK    (1u << 20)
#define FM_AFTUNE_SMOOTH_SHIFT   19u
#define FM_AFTUNE_SMOOTH_MASK    (FM_AFTUNE_REV_HYST | FM_AFTUNE_SCURVE_RACK)
#define FM_AFTUNE_LOCK_STICKY    (1u << 21)
#define FM_AFTUNE_LOCK_VERY      (1u << 22)
#define FM_AFTUNE_LOCK_SHIFT     21u
#define FM_AFTUNE_LOCK_MASK      (FM_AFTUNE_LOCK_STICKY | FM_AFTUNE_LOCK_VERY)
#define FM_AFTUNE_SWITCH_BIT0    (1u << 23)
#define FM_AFTUNE_SWITCH_BIT1    (1u << 24)
#define FM_AFTUNE_SWITCH_SHIFT   23u
#define FM_AFTUNE_SWITCH_MASK    (FM_AFTUNE_SWITCH_BIT0 | FM_AFTUNE_SWITCH_BIT1)
#define FM_AFTUNE_POWER_BIT0     (1u << 25)
#define FM_AFTUNE_POWER_BIT1     (1u << 26)
#define FM_AFTUNE_POWER_SHIFT    25u
#define FM_AFTUNE_POWER_MASK     (FM_AFTUNE_POWER_BIT0 | FM_AFTUNE_POWER_BIT1)
#define FM_AFTUNE_SUBJ_BOXES     (1u << 27)
#define FM_AFTUNE_SUBJ_AE_BIT0   (1u << 28)
#define FM_AFTUNE_SUBJ_AE_BIT1   (1u << 29)
#define FM_AFTUNE_SUBJ_AE_SHIFT  28u
#define FM_AFTUNE_SUBJ_AE_MASK   (FM_AFTUNE_SUBJ_AE_BIT0 | FM_AFTUNE_SUBJ_AE_BIT1)
#define FM_AFTUNE_FAST_CTRL      (1u << 30)

#define FM_AFTUNE_EXTRA_MASK (                                          \
    FM_AFTUNE_DEFOCUS_519F | FM_AFTUNE_PAF120 | FM_AFTUNE_MOTOR_FULL |  \
    FM_AFTUNE_EYE_GRID3X3 | FM_AFTUNE_HONEST_BOX | FM_AFTUNE_SMOOTH_MASK | \
    FM_AFTUNE_LOCK_MASK | FM_AFTUNE_SWITCH_MASK | FM_AFTUNE_POWER_MASK | \
    FM_AFTUNE_SUBJ_BOXES | FM_AFTUNE_SUBJ_AE_MASK | FM_AFTUNE_FAST_CTRL)

#define FM_AFTUNE_BUGFIX_MASK (                                         \
    FM_AFTUNE_DEMOTE_P4 | FM_AFTUNE_PASS2_LOOKUP |                      \
    FM_AFTUNE_PREPASS_CENTER | FM_AFTUNE_REBUILD_LIST |                 \
    FM_AFTUNE_HOLD_REJ2 | FM_AFTUNE_PAF_CLUSTER |                       \
    FM_AFTUNE_TRACK_CHAIN)

#define FM_AFTUNE_FAST60_MASK (FM_AFTUNE_RECT_DEADBAND | FM_AFTUNE_PAF60)

#define FM_AFTUNE_ACTION_S4_MASK (                                      \
    FM_AFTUNE_BUGFIX_MASK | FM_AFTUNE_FAST60_MASK |                     \
    FM_AFTUNE_FIRST_RATE)

#define FM_AFTUNE_PORTRAIT_S5_MASK (                                    \
    FM_AFTUNE_ACTION_S4_MASK | FM_AFTUNE_BACKLASH_A6D |                 \
    FM_AFTUNE_HALF_LEAD)

#define FM_AFTUNE_VIDEO_SMOOTH_MASK (                                   \
    FM_AFTUNE_PORTRAIT_S5_MASK | FM_AFTUNE_A6D_ZERO)

#define FM_AFTUNE_ADAPTIVE_MASK (                                       \
    FM_AFTUNE_PORTRAIT_S5_MASK | FM_AFTUNE_ADAPTIVE_LEAD)

#define FM_AFTUNE_UNTETHERED_DEFAULT (                                  \
    FM_AFTUNE_ADAPTIVE_MASK | FM_AFTUNE_DEFOCUS_519F)

enum {
    FM_AFTUNE_PRESET_OFF = 0,
    FM_AFTUNE_PRESET_BUGFIXES,
    FM_AFTUNE_PRESET_FAST60,
    FM_AFTUNE_PRESET_ACTION_S4,
    FM_AFTUNE_PRESET_ADAPTIVE,
    FM_AFTUNE_PRESET_PORTRAIT_S5,
    FM_AFTUNE_PRESET_VIDEO_SMOOTH,
    FM_AFTUNE_PRESET_COUNT,
};

static const u32 FM_afTunePresetFlags[FM_AFTUNE_PRESET_COUNT] = {
    0u,
    FM_AFTUNE_BUGFIX_MASK,
    FM_AFTUNE_FAST60_MASK,
    FM_AFTUNE_ACTION_S4_MASK,
    FM_AFTUNE_ADAPTIVE_MASK,
    FM_AFTUNE_PORTRAIT_S5_MASK,
    FM_AFTUNE_VIDEO_SMOOTH_MASK,
};

#define DEFAULT_RECT_DEADBAND_PX      12u
#define VIDEO_SMOOTH_RECT_DEADBAND_PX 20u
#define DEFAULT_ADAPTIVE_RATE_SPS     25u

typedef int (*stock_memcmp_fn)(const void *, const void *, u64);
typedef void (*stock_predict_fn)(void *, u32, const void *);
typedef void *(*stock_work_slot_fn)(int);
typedef u32 (*stock_read_cfg_fn)(u32);
typedef void (*stock_slew_limit_fn)(void *, const void *);
typedef void (*stock_clamp_limits_fn)(void *);
typedef void (*stock_kernel_tick_fn)(u32 *);
typedef void (*stock_select_target_fn)(void *, void *, volatile u32 *, void *,
                                       const void *, u32, const void *, u32);

#define STOCK_MEMORY_COMPARE             ((stock_memcmp_fn)0x0153d020ul)
#define STOCK_AF_PREDICT_LENS_DRIVE      ((stock_predict_fn)0x03157d08ul)
#define STOCK_AF_RESULT_WORK_SLOT        ((stock_work_slot_fn)0x0314e00cul)
#define STOCK_READ_CONFIG_BYTE           ((stock_read_cfg_fn)0x0149b0ccul)
#define STOCK_READ_CONFIG_HWORD          ((stock_read_cfg_fn)0x0149b0e0ul)
#define STOCK_AF_TARGET_SLEW_LIMIT       ((stock_slew_limit_fn)0x03154bf0ul)
#define STOCK_AF_TARGET_CLAMP_TO_LIMITS  ((stock_clamp_limits_fn)0x03154b78ul)
#define STOCK_KERNEL_GET_TICK            ((stock_kernel_tick_fn)0x014cf678ul)
#define STOCK_AF_GROUP_SELECT_TARGET     ((stock_select_target_fn)0x03173384ul)

/* Strict-emulator-confirmed Live-View state addresses (firmware/x-h2/5.30/facts.json). */
#define XH2_UI_MODE_ADDR                 0x026b8860ul /* 3 = rec (Live View), 4 = play, 5/6 = setup */
#define XH2_RECORD_MODE_ADDR             0x026802d0ul /* eRecordMode (0x2d = MOVIE; 5.33 0x0267c2d0) */
#define XH2_RECORD_MODE_MOVIE            0x2du
#define XH2_UI_MODE_REC                  3u
#define XH2_MENU_ACTIVE_ADDR             0x024303d8ul /* 0 = menu closed */
#define XH2_KEY_STICK_PUSH               0x43u
#define XH2_KEY_STICK_LEFT               0x41u
#define XH2_KEY_STICK_RIGHT              0x3du
#define XH2_KEY_AEL                      0x2026u
#define XH2_SWITCH_HEARTBEAT_TICKS       25u          /* 250 ms at 100 Hz kernel tick */
#define XH2_TRACK_TOKEN_NONE             0xffffffffu
#define XH2_TRACK_GROUP_MAX              20u
#define XH2_TRACK_GROUP_STRIDE           0x110u
#define XH2_TRACK_FRAME_STRIDE           0x1588u


int FM_afTuneRectMemcmpVeneer(const void *a, const void *b, u64 bytes);
void FM_afTunePredictVeneer(void *record, u32 base_time, const void *fit);
u32 FM_afTuneDefocus519fVeneer(u32 key);
void FM_afTuneDemoteP4Veneer(void);
void FM_afTunePass2LookupVeneer(void);
void FM_afTunePrepassRescueVeneer(void);
void FM_afTuneRebuildListVeneer(void);
u32 FM_afTuneConfigOverrideVeneer(u32 key);
u32 FM_afTuneConfigHwordVeneer(u32 key);
void FM_afTuneHoldUnlockVeneer(void);
void FM_afTuneHoldBreakoutVeneer(void);
void FM_afTuneRej2HoldVeneer(void);
void FM_afTuneTrackMergeSlot6Veneer(void);
void FM_afTuneTrackOobGuardVeneer(void);
void FM_afTuneTrackNextIndexVeneer(void);
void FM_afTuneSlewLimitVeneer(void *record, const void *previous);
void FM_afTuneSelectTargetVeneer(void *result_ptr, void *history_ptr,
                                 volatile u32 *selected_token, void *chase_ptr,
                                 const void *candidate_ptr, u32 mode,
                                 const void *request_ptr, u32 allowed);
u32 FM_afTuneSlotModeVeneer(u32 slot);
u64 FM_afTuneSubjectConvertVeneer(u64 table, u32 key_col, u32 val_col, u64 key);
u32 FM_afTuneSubjectContainsVeneer(u64 table, u32 col, u64 key);
void FM_afTuneValmap1Veneer(void);
void FM_afTuneValmap2Veneer(void);
void FM_afTuneValmap3Veneer(void);
void FM_afTuneValmap4Veneer(void);
void FM_afTuneValmap5Veneer(void);

enum {
    FM_TRAMPOLINE_WRITTEN = 1, FM_TRAMPOLINE_NOT_WRITABLE, FM_TRAMPOLINE_SLOT_NOT_ZERO,
    FM_TRAMPOLINE_ALREADY_WRITTEN, FM_TRAMPOLINE_WRITE_FAILED,
};

struct FM_AfTune {
    volatile u32 flags;                  /* +0x00: feature bitmask (0 = pure stock) */
    volatile u32 rect_deadband;          /* +0x04: pixel threshold (0 -> DEFAULT_RECT_DEADBAND_PX) */
    /* Telemetry counters (u32 from +0x08). Offsets pinned by _Static_assert for asm veneers. */
    u32 rect_calls;                      /* +0x08 */
    u32 rect_exact;                      /* +0x0c */
    u32 rect_suppressed;                 /* +0x10 */
    u32 rect_changed;                    /* +0x14 */
    u32 predict_calls;                   /* +0x18 */
    u32 first_rate_zeroed;               /* +0x1c */
    u32 a6d_damped;                      /* +0x20 */
    u32 lead_halved;                     /* +0x24 */
    u32 defocus_519f_calls;              /* +0x28 */
    u32 defocus_519f_bypassed;           /* +0x2c */
    u32 demote_p4_restored;              /* +0x30 (asm) */
    u32 pass2_fixed;                     /* +0x34 (asm) */
    u32 prepass_center_rescued;          /* +0x38 (asm) */
    u32 rebuild_list_fixed;              /* +0x3c (asm) */
    u32 starts;                          /* +0x40 */
    u32 idles;                           /* +0x44 */
    u32 lead_kept_fast;                  /* +0x48 */
    u32 paf60_applied;                   /* +0x4c */
    u32 paf120_applied;                  /* +0x50 */
    u32 motor_full_applied;              /* +0x54 */
    u32 grid3x3_capped;                  /* +0x58 */
    u32 eye_weights_applied;             /* +0x5c */
    u32 hold_unlock_count;               /* +0x60 (asm) */
    u32 hold_breakout_count;             /* +0x64 (asm) */
    u32 rej2_hold_count;                 /* +0x68 (asm) */
    u32 paf_cluster_applied;             /* +0x6c */
    u32 track_merge_fixed;               /* +0x70 (asm) */
    u32 track_oob_guarded;               /* +0x74 (asm) */
    u32 track_next_fixed;                /* +0x78 (asm) */
    u32 honest_box_applied;              /* +0x7c */
    u32 rev_hyst_suppressed;             /* +0x80 */
    u32 scurve_shaped;                   /* +0x84 */
    u32 slew_calls;                      /* +0x88 */
    u32 lock_depth_applied;              /* +0x8c */
    u32 lock_eye_hyst_applied;           /* +0x90 */
    u32 lock_wait_timeout_applied;       /* +0x94 */
    u32 lock_wait_scale_applied;         /* +0x98 */
    u32 switch_presses;                  /* +0x9c */
    u32 switch_applied;                  /* +0xa0 */
    volatile u32 auto_subject_active;    /* +0xa4 (asm: 1 = native AUTO subject detection active) */
    FM_FocusPatchResult hook[FM_TUNE_SITES];       /* +0xa8..+0x387 (46 * 16 = 0x2e0) */
    FM_FocusPatchResult trampoline[FM_TUNE_SITES]; /* +0x388..+0x667 (46 * 16 = 0x2e0) */
};

_Static_assert(sizeof(struct FM_AfTune) == 0x668, "FM_AfTune size");
_Static_assert(__builtin_offsetof(struct FM_AfTune, flags) == 0x00, "flags");
_Static_assert(__builtin_offsetof(struct FM_AfTune, demote_p4_restored) == 0x30, "demote");
_Static_assert(__builtin_offsetof(struct FM_AfTune, pass2_fixed) == 0x34, "pass2");
_Static_assert(__builtin_offsetof(struct FM_AfTune, prepass_center_rescued) == 0x38, "prepass");
_Static_assert(__builtin_offsetof(struct FM_AfTune, rebuild_list_fixed) == 0x3c, "rebuild");
_Static_assert(__builtin_offsetof(struct FM_AfTune, hold_unlock_count) == 0x60, "hold_unlock");
_Static_assert(__builtin_offsetof(struct FM_AfTune, hold_breakout_count) == 0x64, "hold_breakout");
_Static_assert(__builtin_offsetof(struct FM_AfTune, rej2_hold_count) == 0x68, "rej2_hold");
_Static_assert(__builtin_offsetof(struct FM_AfTune, track_merge_fixed) == 0x70, "track_merge");
_Static_assert(__builtin_offsetof(struct FM_AfTune, track_oob_guarded) == 0x74, "track_oob");
_Static_assert(__builtin_offsetof(struct FM_AfTune, track_next_fixed) == 0x78, "track_next");
_Static_assert(__builtin_offsetof(struct FM_AfTune, rev_hyst_suppressed) == 0x80, "rev_hyst");
_Static_assert(__builtin_offsetof(struct FM_AfTune, scurve_shaped) == 0x84, "scurve");
_Static_assert(__builtin_offsetof(struct FM_AfTune, lock_depth_applied) == 0x8c, "lock_depth");
_Static_assert(__builtin_offsetof(struct FM_AfTune, switch_presses) == 0x9c, "switch_presses");
_Static_assert(__builtin_offsetof(struct FM_AfTune, auto_subject_active) == 0xa4, "auto_subject_active");
_Static_assert(__builtin_offsetof(struct FM_AfTune, hook) == 0xa8, "hook");
_Static_assert(__builtin_offsetof(struct FM_AfTune, trampoline) == 0x388, "trampoline");

struct FM_AfTune FM_afTune;

static u32 firstRateId;
static u32 a6dId;
static u32 halvedId;
static s32 slewPosQ8;
static s32 slewVelQ8;
static s32 slewLastDir;
static u32 slewRevStreak;
static u32 slewLastSeq;
static u32 slewValid;

/* Wait-free SPSC state between UI Task 1 (FM_FocusTune_event) and subjsub (FM_afTuneSelectTargetVeneer). */
static volatile u32 switchLastTick;
static volatile u32 switchLastCount;
static volatile u32 switchReqSeq;
static volatile s32 switchReqDir;
static volatile u32 switchResetSeq;
static u32 switchAckSeq;
static u32 switchResetAck;
static u32 switchPinnedValid;
static u32 switchPinnedToken;
static u32 switchAbsentFrames;
static u32 switchConsumedKey;

/* Wait-free double-buffered subject-box snapshot (subjsub 60 Hz -> UILIB Live-View draw). */
#define XH2_SELECTION_CONTEXT_COPY 0x04d2d000ul
static FM_SubjectBoxSnapshot subjBoxBuf[2];
static volatile u32 subjBoxIdx;

void FM_FocusTune_readSubjectBoxes(FM_SubjectBoxSnapshot *out)
{
    if (out == 0)
        return;
    u32 idx = __atomic_load_n(&subjBoxIdx, __ATOMIC_ACQUIRE) & 1u;
    *out = subjBoxBuf[idx];
}

/* ---- C veneers for clean BL hook sites ---------------------------------- */

int FM_afTuneRectMemcmpVeneer(const void *a, const void *b, u64 bytes)
{
    FM_afTune.rect_calls++;
    int diff = STOCK_MEMORY_COMPARE(a, b, bytes);
    if (diff == 0) {
        FM_afTune.rect_exact++;
        return 0;
    }
    if ((FM_afTune.flags & FM_AFTUNE_RECT_DEADBAND) == 0 || bytes == 0 || (bytes & 15ul) != 0) {
        FM_afTune.rect_changed++;
        return diff;
    }
    u32 threshold = FM_afTune.rect_deadband;
    if (threshold == 0)
        threshold = DEFAULT_RECT_DEADBAND_PX;
    const u8 *pa = (const u8 *)a;
    const u8 *pb = (const u8 *)b;
    /* Read each u32 little-endian word safely without assuming alignment. */
    for (u64 off = 0; off < bytes; off += 4) {
        s32 va = (s32)((u32)pa[off] | ((u32)pa[off + 1] << 8) |
                       ((u32)pa[off + 2] << 16) | ((u32)pa[off + 3] << 24));
        s32 vb = (s32)((u32)pb[off] | ((u32)pb[off + 1] << 8) |
                       ((u32)pb[off + 2] << 16) | ((u32)pb[off + 3] << 24));
        s32 delta = va - vb;
        if (delta < 0)
            delta = -delta;
        if ((u32)delta > threshold) {
            FM_afTune.rect_changed++;
            return diff;
        }
    }
    FM_afTune.rect_suppressed++;
    return 0;
}

void FM_afTunePredictVeneer(void *record, u32 base_time, const void *fit)
{
    STOCK_AF_PREDICT_LENS_DRIVE(record, base_time, fit);
    FM_afTune.predict_calls++;

    u32 flags = FM_afTune.flags;
    int bif_pred = FM_BifAction_predictEnabled();
    if ((flags & (FM_AFTUNE_FIRST_RATE | FM_AFTUNE_HALF_LEAD | FM_AFTUNE_BACKLASH_A6D)) == 0 && !bif_pred)
        return;

    u32 id = *(const volatile u16 *)RECORD_COUNTER;
    if (record == 0 || record != STOCK_AF_RESULT_WORK_SLOT((int)id))
        return;

    volatile u8 *rec = (volatile u8 *)record;
    u8 phase = rec[0xa53];
    if (phase < 1 || phase > 3 || *(const volatile u16 *)(rec + 0x0e) < 3)
        return;

    if (flags & FM_AFTUNE_FIRST_RATE) {
        const volatile u8 *prev = (const volatile u8 *)STOCK_AF_RESULT_WORK_SLOT((int)id - 1);
        if (prev != 0 && FM_AfFirstRate_afterUnmeasured(prev[0xa53])) {
            *(volatile u32 *)(rec + 0xa70) = 0;
            *(volatile s16 *)(rec + 0xa58) = 0;
            *(volatile u32 *)(rec + 0xa5c) = 0;
            if (firstRateId != id) {
                firstRateId = id;
                FM_afTune.first_rate_zeroed++;
            }
            return;
        }
    }

    if ((flags & FM_AFTUNE_BACKLASH_A6D) && phase == 1 && rec[0xa6d] == 1) {
        if (flags & FM_AFTUNE_A6D_ZERO) {
            *(volatile s16 *)(rec + 0xa58) = 0;
            *(volatile u32 *)(rec + 0xa5c) = 0;
        } else {
            *(volatile s16 *)(rec + 0xa58) = (s16)FM_AfLead_half(*(const volatile s16 *)(rec + 0xa58));
            *(volatile FM_s32 *)(rec + 0xa5c) = FM_AfLead_half(*(const volatile FM_s32 *)(rec + 0xa5c));
        }
        if (a6dId != id) {
            a6dId = id;
            FM_afTune.a6d_damped++;
        }
    }

    if (flags & FM_AFTUNE_HALF_LEAD) {
        int halve = 1;
        if (flags & FM_AFTUNE_ADAPTIVE_LEAD) {
            s32 rate = *(const volatile s32 *)(rec + 0xa70);
            if (rate < 0)
                rate = -rate;
            if ((u32)rate >= DEFAULT_ADAPTIVE_RATE_SPS) {
                halve = 0;
                if (halvedId != id) {
                    halvedId = id;
                    FM_afTune.lead_kept_fast++;
                }
            }
        }
        if (halve) {
            *(volatile s16 *)(rec + 0xa58) = (s16)FM_AfLead_half(*(const volatile s16 *)(rec + 0xa58));
            *(volatile FM_s32 *)(rec + 0xa5c) = FM_AfLead_half(*(const volatile FM_s32 *)(rec + 0xa5c));
            if (halvedId != id) {
                halvedId = id;
                FM_afTune.lead_halved++;
            }
        }
    }

    /* BIF PREDICT: in Electronic Shutter (0x02680448 == 1), trim stock's excess mechanical
     * curtain-lag horizon (~32 ms + mode delay) by 25% so incoming birds do not front-focus. */
    if (bif_pred && *(const volatile u32 *)0x02680448ul == 1u) {
        s32 c16 = (s32)*(const volatile s16 *)(rec + 0xa58);
        s32 c32 = *(const volatile s32 *)(rec + 0xa5c);
        *(volatile s16 *)(rec + 0xa58) = (s16)((c16 * 3) / 4);
        *(volatile s32 *)(rec + 0xa5c) = (c32 * 3) / 4;
    }
}

u32 FM_afTuneConfigOverrideVeneer(u32 key)
{
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_ACQUIRE);
    if ((flags & FM_AFTUNE_PAF60) != 0 && key == 0x10109u) {
        FM_afTune.paf60_applied++;
        return 60u;
    }
    if ((flags & FM_AFTUNE_PAF120) != 0 && key == 0x57d8u) {
        FM_afTune.paf120_applied++;
        return 1u;
    }
    if ((flags & FM_AFTUNE_MOTOR_FULL) != 0 && key == 0x5a61u &&
        *(const volatile u32 *)XH2_RECORD_MODE_ADDR != XH2_RECORD_MODE_MOVIE) {
        FM_afTune.motor_full_applied++;
        return 0u;
    }
    if ((flags & FM_AFTUNE_EYE_GRID3X3) != 0) {
        if ((key >= 0x115b0u && key <= 0x115b3u) ||
            (key >= 0x115b6u && key <= 0x115b9u)) {
            FM_afTune.grid3x3_capped++;
            return 100u;
        }
        if (key == 0x512bu) {
            FM_afTune.eye_weights_applied++;
            return 180u;
        }
        if (key == 0x512cu) {
            FM_afTune.eye_weights_applied++;
            return 140u;
        }
        if (key == 0x512du) {
            FM_afTune.eye_weights_applied++;
            return 5u;
        }
        if (key == 0x5135u) {
            FM_afTune.eye_weights_applied++;
            return 1u;
        }
    }
    if ((flags & FM_AFTUNE_PAF_CLUSTER) != 0) {
        if (key == 0x11571u) {
            FM_afTune.paf_cluster_applied++;
            return 8u; /* cluster_cap: stock 4 -> 8 */
        }
        if (key == 0x1159eu) {
            FM_afTune.paf_cluster_applied++;
            return 30u; /* weight_pct_max: stock 25 -> 30 (fixes V%2 even parity leak) */
        }
    }
    if ((flags & FM_AFTUNE_HONEST_BOX) != 0) {
        if (key == 0x514au) {
            FM_afTune.honest_box_applied++;
            return 6u; /* normal green threshold: stock 50 -> 6 DOF units */
        }
        if (key == 0x5149u) {
            FM_afTune.honest_box_applied++;
            return 8u; /* wide/hysteresis green threshold: stock 160 -> 8 DOF units */
        }
    }
    u32 lock_mode = (flags & FM_AFTUNE_LOCK_MASK) >> FM_AFTUNE_LOCK_SHIFT;
    if (lock_mode != 0u) {
        if (key == 0x209eeu) {
            FM_afTune.lock_depth_applied++;
            return 10u; /* association_depth: stock 5 -> 10 (full 10-frame ring, 167 ms @ 60 Hz) */
        }
        if (key == 0x209e8u) {
            FM_afTune.lock_eye_hyst_applied++;
            return (lock_mode >= 2u) ? 50u : 65u; /* eye_switch_area_ratio_pct: stock 90 -> 65 / 50 */
        }
    }
    return STOCK_READ_CONFIG_BYTE(key);
}

/* RAM-only override for halfword WaitArea config reads in af_group_select_target:
 *   mode 0 (STOCK):       pure stock pass-through (500 ms timeout; 3.0x / 30.0x WaitArea scale)
 *   mode 1 (STICKY):      900 ms timeout; narrow broken 30.0x full-frame scales -> 3.5x
 *   mode 2 (VERY STICKY): 1500 ms timeout; narrow all WaitArea scales -> 2.5x */
u32 FM_afTuneConfigHwordVeneer(u32 key)
{
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_ACQUIRE);
    u32 lock_mode = (flags & FM_AFTUNE_LOCK_MASK) >> FM_AFTUNE_LOCK_SHIFT;
    if (lock_mode != 0u) {
        if (key == 0x208eau || key == 0x208f1u || key == 0x208f7u ||
            key == 0x208fdu || key == 0x20a62u) {
            FM_afTune.lock_wait_timeout_applied++;
            return (lock_mode >= 2u) ? 1500u : 900u;
        }
        if (key == 0x208e6u || key == 0x208e8u || key == 0x208edu || key == 0x208efu ||
            key == 0x208f3u || key == 0x208f5u || key == 0x208f9u || key == 0x208fbu) {
            FM_afTune.lock_wait_scale_applied++;
            return (lock_mode >= 2u) ? 25u : 35u; /* 2.5x / 3.5x instead of stock 30.0x */
        }
        if (lock_mode >= 2u && (key == 0x20a5eu || key == 0x20a60u)) {
            FM_afTune.lock_wait_scale_applied++;
            return 25u; /* tighten stock 3.0x local WaitArea -> 2.5x */
        }
    }
    return STOCK_READ_CONFIG_HWORD(key);
}

u32 FM_afTuneDefocus519fVeneer(u32 key)
{
    FM_afTune.defocus_519f_calls++;
    u32 val = STOCK_READ_CONFIG_BYTE(key);
    if ((FM_afTune.flags & FM_AFTUNE_DEFOCUS_519F) == 0u)
        return val;
    u32 id = *(const volatile u16 *)RECORD_COUNTER;
    const volatile u8 *rec = (const volatile u8 *)STOCK_AF_RESULT_WORK_SLOT((int)id);
    if (rec != 0) {
        s16 def = *(const volatile s16 *)(rec + 0xa56);
        u32 out = FM_AfDefocusScale_select(1u, def, FM_AF_DEFOCUS_SCALE_DEFAULT_DEADBAND,
                                           FM_AF_DEFOCUS_SCALE_OVERRIDE, val);
        if (out != (val & 0xffu)) {
            FM_afTune.defocus_519f_bypassed++;
            return out;
        }
    }
    return val;
}

static u32 isqrt64(u64 n)
{
    if (n == 0ul)
        return 0u;
    u64 bit = 1ul << 62;
    while (bit > n)
        bit >>= 2;
    u64 res = 0ul;
    while (bit != 0ul) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (u32)res;
}

/* Optional focus-transition smoothing veneer on af_target_slew_limit (0x03154bf0):
 *   mode 0 (OFF):       pure stock pass-through
 *   mode 1 (GENTLE):    stock slew + gentle direction-reversal hysteresis (1.5x DOF, 2-frame confirm)
 *   mode 2 (S-CURVE):   critically-damped Q8 S-curve (3.0 DOF/f max vel, 0.5 DOF/f^2 accel) + reversal hysteresis
 *   mode 3 (CINE SLOW): silky slow Q8 S-curve (1.5 DOF/f max vel, 0.19 DOF/f^2 accel) + reversal hysteresis */
void FM_afTuneSlewLimitVeneer(void *record, const void *previous)
{
    volatile u8 *rec = (volatile u8 *)record;
    const volatile u8 *prev = (const volatile u8 *)previous;
    s16 raw_target = (rec != 0) ? *(const volatile s16 *)(rec + 0xaaa) : 0;

    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_ACQUIRE);
    u32 mode = (flags & FM_AFTUNE_SMOOTH_MASK) >> FM_AFTUNE_SMOOTH_SHIFT;

    /* BIF PREDICT + FOCUS SMOOTH OFF: bypass stock's 50% half-step slew compression so
     * rapid-approach jumps execute at 100% step, clamping only to lens drive limits. */
    if (mode == 0u && rec != 0 && FM_BifAction_predictEnabled()) {
        STOCK_AF_TARGET_CLAMP_TO_LIMITS(record);
        FM_afTune.slew_calls++;
        slewValid = 0u;
        return;
    }

    STOCK_AF_TARGET_SLEW_LIMIT(record, previous);
    FM_afTune.slew_calls++;

    if (mode == 0u || rec == 0) {
        slewValid = 0u;
        return;
    }

    s16 stock_target = *(const volatile s16 *)(rec + 0xaaa);
    u16 seq = *(const volatile u16 *)(rec + 0x0e);
    u8 source_kind = rec[0x04];
    u8 fallback = rec[0xa5a];
    u8 phase = rec[0xa53];

    /* Compute wrapped ms delta against previous record (candidate_time wraps at 1,000,000 ms). */
    u32 dt = 0u;
    if (prev != 0) {
        u32 now_t = *(const volatile u32 *)(rec + 0xab8);
        u32 prev_t = *(const volatile u32 *)(prev + 0xab8);
        dt = (now_t >= prev_t) ? (now_t - prev_t) : (now_t + 1000000u - prev_t);
    }

    /* Reset cleanly on a new AF run, fallback, unsupported source kind, or pause > 250 ms. */
    if (prev == 0 || seq == 0u || !slewValid || seq <= slewLastSeq ||
        source_kind == 0u || source_kind == 7u || fallback == 1u || dt > 250u) {
        slewPosQ8 = (s32)stock_target << 8;
        slewVelQ8 = 0;
        slewLastDir = 0;
        slewRevStreak = 0u;
        slewLastSeq = seq;
        slewValid = 1u;
        return;
    }
    slewLastSeq = seq;

    /* On AF_PHASE_HOLD (5), freeze cleanly with zero velocity so hold never drifts. */
    if (phase == 5u) {
        slewPosQ8 = (s32)stock_target << 8;
        slewVelQ8 = 0;
        slewRevStreak = 0u;
        return;
    }

    s32 scale = (s32)*(const volatile u16 *)(rec + 0x3c);
    if (scale < 1)
        scale = 1;

    s32 prev_target = (s32)*(const volatile s16 *)(prev + 0xaaa);
    /* Mode 1 (GENTLE) layers hysteresis on stock_target; modes 2/3 shape raw_target cleanly. */
    s32 desired = (mode == 1u) ? (s32)stock_target : (s32)raw_target;
    s32 anchor = (mode == 1u) ? prev_target
                              : ((slewPosQ8 + (slewPosQ8 >= 0 ? 128 : -128)) / 256);
    s32 err = desired - anchor;
    s32 dir = (err > 0) ? 1 : (err < 0 ? -1 : 0);
    s32 abs_err = (err < 0) ? -err : err;

    /* ---- #2: Gentle direction-reversal hysteresis ---- */
    if (slewLastDir != 0 && dir != 0 && dir != slewLastDir) {
        s32 rev_thresh = (mode == 1u) ? ((3 * scale) / 2) : (2 * scale);
        s32 min_thresh = (mode == 1u) ? 2 : 3;
        if (rev_thresh < min_thresh)
            rev_thresh = min_thresh;
        u32 needed_streak = (mode == 1u) ? 2u : 3u;
        if (abs_err < rev_thresh) {
            slewRevStreak++;
            if (slewRevStreak < needed_streak) {
                desired = anchor;
                err = 0;
                dir = 0;
                abs_err = 0;
                slewVelQ8 = 0;
                FM_afTune.rev_hyst_suppressed++;
            } else {
                slewRevStreak = 0u;
                slewLastDir = dir;
            }
        } else {
            slewRevStreak = 0u;
            slewLastDir = dir;
        }
    } else if (dir != 0) {
        slewRevStreak = 0u;
        slewLastDir = dir;
    }

    if (mode == 1u) {
        if (desired != (s32)stock_target) {
            *(volatile s16 *)(rec + 0xaaa) = (s16)desired;
            STOCK_AF_TARGET_CLAMP_TO_LIMITS(record);
        }
        slewPosQ8 = (s32)*(const volatile s16 *)(rec + 0xaaa) << 8;
        slewVelQ8 = 0;
        return;
    }

    /* ---- #1: Zero-overshoot Q8 S-curve (ease-in / cruise / ease-out) ---- */
    s32 max_vel_q8 = (mode == 2u) ? (scale * 768) : (scale * 384);   /* 3.0 vs 1.5 DOF/frame */
    s32 max_acc_q8 = (mode == 2u) ? (scale * 128) : (scale * 48);    /* 0.5 vs 0.19 DOF/frame^2 */
    if (max_acc_q8 < 32)
        max_acc_q8 = 32;

    s32 err_q8 = (desired << 8) - slewPosQ8;
    s32 abs_err_q8 = (err_q8 < 0) ? -err_q8 : err_q8;

    if (abs_err_q8 <= scale * 32) {
        /* Within 0.125 DOF: settle cleanly onto target without tail creep. */
        slewPosQ8 = desired << 8;
        slewVelQ8 = 0;
    } else {
        /* Exact stopping-distance speed cap: v <= sqrt(2 * a * |err|) guarantees zero overshoot. */
        u64 brake_arg = 2ul * (u64)(u32)max_acc_q8 * (u64)(u32)abs_err_q8;
        s32 v_brake_q8 = (s32)isqrt64(brake_arg);
        s32 v_des_mag = max_vel_q8;
        if (v_brake_q8 < v_des_mag)
            v_des_mag = v_brake_q8;
        if (abs_err_q8 < v_des_mag)
            v_des_mag = abs_err_q8;
        s32 v_des_q8 = (err_q8 >= 0) ? v_des_mag : -v_des_mag;

        s32 dv = v_des_q8 - slewVelQ8;
        s32 cur_speed = (slewVelQ8 < 0) ? -slewVelQ8 : slewVelQ8;
        /* Allow 2x decel when braking for a sudden target stop so it never overshoots. */
        s32 acc_lim = (cur_speed > v_brake_q8 || (slewVelQ8 != 0 && ((slewVelQ8 > 0) != (err_q8 > 0))))
                          ? (max_acc_q8 * 2)
                          : max_acc_q8;
        if (dv > acc_lim)
            dv = acc_lim;
        else if (dv < -acc_lim)
            dv = -acc_lim;
        slewVelQ8 += dv;

        /* Prevent single-step overshoot past desired target on final settling tick. */
        if ((err_q8 > 0 && slewVelQ8 > err_q8) || (err_q8 < 0 && slewVelQ8 < err_q8))
            slewVelQ8 = err_q8;
        slewPosQ8 += slewVelQ8;
    }

    s32 rounded = (slewPosQ8 + (slewPosQ8 >= 0 ? 128 : -128)) / 256;
    if (rounded < -32768)
        rounded = -32768;
    else if (rounded > 32767)
        rounded = 32767;
    *(volatile s16 *)(rec + 0xaaa) = (s16)rounded;
    STOCK_AF_TARGET_CLAMP_TO_LIMITS(record);
    s16 clamped = *(const volatile s16 *)(rec + 0xaaa);
    if ((s32)clamped != rounded) {
        /* Sync filter state if physical lens stop clamped the target. */
        slewPosQ8 = (s32)clamped << 8;
        slewVelQ8 = 0;
    }
    if ((s32)clamped != (s32)raw_target)
        FM_afTune.scurve_shaped++;
}

/* Pick a representative class index from head.class_mask (prefer Face 2 -> Head 1 -> Body 0 -> Eyes -> any). */
static u32 select_group_sort_class(u16 class_mask)
{
    static const u8 pref[8] = {2u, 1u, 0u, 3u, 4u, 5u, 6u, 7u};
    for (u32 i = 0u; i < 8u; ++i) {
        u32 c = pref[i];
        if ((class_mask & (1u << c)) != 0u)
            return c;
    }
    return 8u;
}

struct switch_order_entry {
    u32 token;
    s32 cx;
    s32 cy;
    s32 left;
    s32 top;
    u32 width;
    u32 height;
};

static u16 norm_coord_10k(s32 val, s32 orig, u32 dim)
{
    s32 rel = val - orig;
    if (rel <= 0)
        return 0u;
    if ((u32)rel >= dim)
        return 10000u;
    return (u16)(((uint64_t)(u32)rel * 10000ull) / (uint64_t)dim);
}

static void publish_subject_boxes(const struct switch_order_entry *order, u32 valid,
                                  const volatile u32 *selected_token,
                                  const void *result_ptr, u32 now_tick)
{
    const volatile u8 *ctx = (const volatile u8 *)XH2_SELECTION_CONTEXT_COPY;
    u32 x_orig = *(const volatile u16 *)(ctx + 0x58u);
    u32 y_orig = *(const volatile u16 *)(ctx + 0x5cu);
    u32 img_h  = *(const volatile u16 *)(ctx + 0x60u);
    u32 img_w  = *(const volatile u16 *)(ctx + 0x64u);
    /* When DV720 TELE-CROP is active, af_nms_and_select has already remapped boxes back to
     * full-frame 640x480 space; normalize against the uncropped canvas, not the 2x window. */
    u32 fx = 0u, fy = 0u, fw = 0u, fh = 0u;
    if (FM_BifAction_fullCanvas(&fx, &fy, &fw, &fh)) {
        x_orig = fx;
        y_orig = fy;
        img_w = fw;
        img_h = fh;
    } else if (img_w < 64u || img_h < 64u) {
        /* Fallback to native 640x480 detector canvas before first 0x04d2d000 copy. */
        x_orig = 0u;
        y_orig = 0u;
        img_w = 640u;
        img_h = 480u;
    }

    u32 next = (__atomic_load_n(&subjBoxIdx, __ATOMIC_RELAXED) ^ 1u) & 1u;
    FM_SubjectBoxSnapshot *dst = &subjBoxBuf[next];
    dst->ticks = now_tick;
    dst->img_w = (u16)img_w;
    dst->img_h = (u16)img_h;
    dst->pad = 0u;

    if (valid == 0u) {
        dst->count = 0u;
        __atomic_store_n(&subjBoxIdx, next, __ATOMIC_RELEASE);
        return;
    }

    u32 active_tok = (selected_token != 0) ? *selected_token : XH2_TRACK_TOKEN_NONE;
    if (active_tok == XH2_TRACK_TOKEN_NONE && result_ptr != 0)
        active_tok = *(const volatile u32 *)((const volatile u8 *)result_ptr + 0x08u + 0x108u);

    u32 n = valid > FM_SUBJECT_BOX_MAX ? FM_SUBJECT_BOX_MAX : valid;
    u32 out_n = 0u;
    for (u32 i = 0u; i < n; ++i) {
        if (order[i].width == 0u || order[i].height == 0u)
            continue;
        u16 x1 = norm_coord_10k(order[i].left, (s32)x_orig, img_w);
        u16 y1 = norm_coord_10k(order[i].top, (s32)y_orig, img_h);
        u16 x2 = norm_coord_10k(order[i].left + (s32)order[i].width, (s32)x_orig, img_w);
        u16 y2 = norm_coord_10k(order[i].top + (s32)order[i].height, (s32)y_orig, img_h);
        if (x2 <= x1 || y2 <= y1)
            continue;
        dst->boxes[out_n].x1 = x1;
        dst->boxes[out_n].y1 = y1;
        dst->boxes[out_n].x2 = x2;
        dst->boxes[out_n].y2 = y2;
        dst->boxes[out_n].active = (order[i].token == active_tok) ? 1u : 0u;
        dst->boxes[out_n].pad[0] = 0u;
        dst->boxes[out_n].pad[1] = 0u;
        dst->boxes[out_n].pad[2] = 0u;
        out_n++;
    }
    dst->count = (u16)out_n;
    __atomic_store_n(&subjBoxIdx, next, __ATOMIC_RELEASE);
}

/* Live-View multi-subject button-cycling wrapper on BL af_group_select_target (0x03174afc):
 *   - stamps 100 Hz kernel tick + valid group count for FM_FocusTune_event's Live-View guard
 *   - sorts detected groups left-to-right by box center x so cycling is deterministic
 *   - handles wait-free user switch requests and keeps the chosen subject pinned until
 *     switched again or absent beyond WaitArea + 10 frames
 *   - when SUBJECT BOXES is ON, publishes normalized candidate + active boxes for Live View. */
void FM_afTuneSelectTargetVeneer(void *result_ptr, void *history_ptr,
                                 volatile u32 *selected_token, void *chase_ptr,
                                 const void *candidate_ptr, u32 mode,
                                 const void *request_ptr, u32 allowed)
{
    struct switch_order_entry order[XH2_TRACK_GROUP_MAX];
    u32 valid = 0u;

    if (result_ptr != 0) {
        const volatile u8 *res = (const volatile u8 *)result_ptr;
        u32 count = *(const volatile u16 *)res;
        if (count > XH2_TRACK_GROUP_MAX)
            count = XH2_TRACK_GROUP_MAX;
        for (u32 i = 0u; i < count; ++i) {
            const volatile u8 *grp = res + 0x08u + i * XH2_TRACK_GROUP_STRIDE;
            u16 mask = *(const volatile u16 *)(grp + 0x04u);
            u32 cls = select_group_sort_class(mask);
            if (cls >= 8u)
                continue;
            const volatile u8 *rec = grp + 0x08u + cls * 0x20u;
            s32 left = *(const volatile s32 *)(rec + 0x00u);
            s32 top = *(const volatile s32 *)(rec + 0x04u);
            u32 height = *(const volatile u32 *)(rec + 0x08u);
            u32 width = *(const volatile u32 *)(rec + 0x0cu);
            u32 tok = *(const volatile u32 *)(grp + 0x108u);
            order[valid].token = tok;
            order[valid].cx = left + (s32)(width >> 1);
            order[valid].cy = top + (s32)(height >> 1);
            order[valid].left = left;
            order[valid].top = top;
            order[valid].width = width;
            order[valid].height = height;
            valid++;
        }
        /* Insertion-sort ascending by (cx, cy, token) for deterministic left-to-right cycling. */
        for (u32 i = 1u; i < valid; ++i) {
            u32 j = i;
            while (j > 0u) {
                int swap = 0;
                if (order[j].cx < order[j - 1u].cx)
                    swap = 1;
                else if (order[j].cx == order[j - 1u].cx && order[j].cy < order[j - 1u].cy)
                    swap = 1;
                else if (order[j].cx == order[j - 1u].cx && order[j].cy == order[j - 1u].cy &&
                         order[j].token < order[j - 1u].token)
                    swap = 1;
                if (!swap)
                    break;
                struct switch_order_entry tmp = order[j];
                order[j] = order[j - 1u];
                order[j - 1u] = tmp;
                j--;
            }
        }
    }

    u32 now_tick = 0u;
    STOCK_KERNEL_GET_TICK(&now_tick);
    __atomic_store_n(&switchLastTick, now_tick, __ATOMIC_RELEASE);
    __atomic_store_n(&switchLastCount, valid, __ATOMIC_RELEASE);

    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_ACQUIRE);
    u32 sw_mode = (flags & FM_AFTUNE_SWITCH_MASK) >> FM_AFTUNE_SWITCH_SHIFT;
    u32 rseq = __atomic_load_n(&switchResetSeq, __ATOMIC_ACQUIRE);
    if (sw_mode == 0u || rseq != switchResetAck) {
        switchResetAck = rseq;
        switchPinnedValid = 0u;
        switchPinnedToken = XH2_TRACK_TOKEN_NONE;
        switchAbsentFrames = 0u;
        switchAckSeq = __atomic_load_n(&switchReqSeq, __ATOMIC_ACQUIRE);
        STOCK_AF_GROUP_SELECT_TARGET(result_ptr, history_ptr, selected_token, chase_ptr,
                                     candidate_ptr, mode, request_ptr, allowed);
        if ((flags & (FM_AFTUNE_SUBJ_BOXES | FM_AFTUNE_SUBJ_AE_BIT1)) != 0u ||
            FM_BifAction_teleCropMode() != 0u)
            publish_subject_boxes(order, valid, selected_token, result_ptr, now_tick);
        return;
    }

    u32 req_seq = __atomic_load_n(&switchReqSeq, __ATOMIC_ACQUIRE);
    if (req_seq != switchAckSeq) {
        s32 dir = switchReqDir;
        switchAckSeq = req_seq;
        if (valid >= 2u && selected_token != 0) {
            u32 cur_tok = *selected_token;
            if (cur_tok == XH2_TRACK_TOKEN_NONE && result_ptr != 0)
                cur_tok = *(const volatile u32 *)((const volatile u8 *)result_ptr + 0x08u + 0x108u);
            u32 cur_pos = 0u;
            for (u32 i = 0u; i < valid; ++i) {
                if (order[i].token == cur_tok) {
                    cur_pos = i;
                    break;
                }
            }
            u32 next_pos = (dir >= 0) ? ((cur_pos + 1u) % valid)
                                      : ((cur_pos + valid - 1u) % valid);
            u32 next_tok = order[next_pos].token;
            switchPinnedValid = 1u;
            switchPinnedToken = next_tok;
            switchAbsentFrames = 0u;
            *selected_token = next_tok;
            if (chase_ptr != 0)
                *(volatile u32 *)chase_ptr = 0u; /* exit any old WaitArea immediately */
            if (history_ptr != 0 && *(const volatile u8 *)history_ptr >= 2u) {
                /* Sync frames[1].selected_token so Step A does not chase back to the old subject. */
                *(volatile u32 *)((volatile u8 *)history_ptr + 0x08u + XH2_TRACK_FRAME_STRIDE + 0x1554u) =
                    next_tok;
            }
            FM_afTune.switch_applied++;
        }
    } else if (switchPinnedValid != 0u && selected_token != 0) {
        int found = 0;
        for (u32 i = 0u; i < valid; ++i) {
            if (order[i].token == switchPinnedToken) {
                found = 1;
                break;
            }
        }
        if (found) {
            switchAbsentFrames = 0u;
            if (*selected_token != switchPinnedToken) {
                *selected_token = switchPinnedToken;
                if (chase_ptr != 0)
                    *(volatile u32 *)chase_ptr = 0u;
                if (history_ptr != 0 && *(const volatile u8 *)history_ptr >= 2u) {
                    *(volatile u32 *)((volatile u8 *)history_ptr + 0x08u + XH2_TRACK_FRAME_STRIDE + 0x1554u) =
                        switchPinnedToken;
                }
            }
        } else {
            u32 wait_active = (chase_ptr != 0) ? (*(const volatile u32 *)chase_ptr == 1u) : 0u;
            if (wait_active) {
                switchAbsentFrames = 0u;
            } else {
                switchAbsentFrames++;
                if (switchAbsentFrames > 10u) {
                    switchPinnedValid = 0u;
                    switchPinnedToken = XH2_TRACK_TOKEN_NONE;
                    switchAbsentFrames = 0u;
                }
            }
        }
    }

    STOCK_AF_GROUP_SELECT_TARGET(result_ptr, history_ptr, selected_token, chase_ptr,
                                 candidate_ptr, mode, request_ptr, allowed);
    if ((flags & (FM_AFTUNE_SUBJ_BOXES | FM_AFTUNE_SUBJ_AE_BIT1)) != 0u ||
        FM_BifAction_teleCropMode() != 0u)
        publish_subject_boxes(order, valid, selected_token, result_ptr, now_tick);
}

/* ---- Native SUBJECT AUTO (ported from X-H2 5.33 ILFforever/xh2-megathread) ----
 * Adds native 7th AUTO value (UI 6 -> mask 0x3f0, Q code 8) to Stills/Movie SUBJECT
 * DETECTION SETTING (0x620/0x621) and Q-Menu grid (0x622/0x623), plus the eye-priority
 * fix on slot->mode map entries [8],[9] so animals & birds keep their eye box under AUTO.
 * 100% RAM-only via writable .text hooks + shadow menu nodes (zero .rodata/page-table writes). */

const u32 FM_afTuneAutoTypeValList[8][4] = {
    {0u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu},
    {1u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu},
    {2u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu},
    {3u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu},
    {4u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu},
    {5u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu},
    {6u, 0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu}, /* AUTO */
    {0xffffu, 0xffffu, 0xffffu, 0xffffu},
};

const u32 FM_afTuneAutoQValList[9][4] = {
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 2u}, /* ANIMAL */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 3u}, /* BIRD */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 4u}, /* AUTOMOBILE */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 5u}, /* MOTORCYCLE & BIKE */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 6u}, /* AIRPLANE */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 7u}, /* TRAIN */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 1u}, /* OFF */
    {0x7ffffffeu, 0x7ffffffeu, 0x7ffffffeu, 8u}, /* AUTO (ON + type 6) */
    {0xffffu, 0xffffu, 0xffffu, 0xffffu},
};

/* Stock subject converter tables (0x018be4d0) + AUTO row {0x3f0, 0, 6, 7} in table 1. */
static const u64 FM_subjectTable0[6][4] = {
    {0x1ul, 0ul, 3ul, 0ul},
    {0x2ul, 0ul, 0ul, 1ul},
    {0x4ul, 0ul, 1ul, 2ul},
    {0x8ul, 0ul, 2ul, 3ul},
    {0x0ul, 1ul, 3ul, 4ul},
    {0xfffful, 0xfffful, 0xfffful, 0xfffful},
};

static const u64 FM_subjectTable1Stock[8][4] = {
    {0x10ul,  0ul, 0ul, 0ul},
    {0x20ul,  0ul, 1ul, 1ul},
    {0x40ul,  0ul, 2ul, 2ul},
    {0x80ul,  0ul, 3ul, 3ul},
    {0x100ul, 0ul, 4ul, 4ul},
    {0x200ul, 0ul, 5ul, 5ul},
    {0x0ul,   1ul, 0ul, 6ul},
    {0xfffful, 0xfffful, 0xfffful, 0xfffful},
};

static const u64 FM_subjectTable1Auto[9][4] = {
    {0x10ul,  0ul, 0ul, 0ul},
    {0x20ul,  0ul, 1ul, 1ul},
    {0x40ul,  0ul, 2ul, 2ul},
    {0x80ul,  0ul, 3ul, 3ul},
    {0x100ul, 0ul, 4ul, 4ul},
    {0x200ul, 0ul, 5ul, 5ul},
    {0x0ul,   1ul, 0ul, 6ul},
    {0x3f0ul, 0ul, 6ul, 7ul}, /* AUTO: all six subject bits */
    {0xfffful, 0xfffful, 0xfffful, 0xfffful},
};

/* Site 0x0316f360: slot -> priority-mode map (slots 8,9 airplane/train: 0 -> 3 for eye priority). */
u32 FM_afTuneSlotModeVeneer(u32 slot)
{
    static const u32 stock_map[10] = {0u, 3u, 2u, 1u, 3u, 3u, 3u, 3u, 0u, 0u};
    static const u32 auto_map[10]  = {0u, 3u, 2u, 1u, 3u, 3u, 3u, 3u, 3u, 3u};
    if (slot > 9u)
        return 4u;
    u32 active = __atomic_load_n(&FM_afTune.auto_subject_active, __ATOMIC_ACQUIRE);
    return active ? auto_map[slot] : stock_map[slot];
}

/* Site 0x01337778: subject/face table converter (rows of 4 u64, 0xffff ends). */
u64 FM_afTuneSubjectConvertVeneer(u64 table, u32 key_col, u32 val_col, u64 key)
{
    const u64 (*rows)[4];
    if (table == 0ul) {
        rows = FM_subjectTable0;
    } else if (table == 1ul) {
        u32 active = __atomic_load_n(&FM_afTune.auto_subject_active, __ATOMIC_ACQUIRE);
        rows = active ? FM_subjectTable1Auto : FM_subjectTable1Stock;
    } else {
        return 0ul;
    }
    if (key_col > 3u || val_col > 3u || rows[0][key_col] == 0xfffful)
        return 0ul;
    u64 value = 0ul;
    for (u32 i = 0u; rows[i][key_col] != 0xfffful; ++i) {
        value = rows[i][val_col];
        if (rows[i][key_col] == key)
            return value;
    }
    return value;
}

/* Site 0x01337934: subject/face table membership check (returns 1 if key in table[*][col]). */
u32 FM_afTuneSubjectContainsVeneer(u64 table, u32 col, u64 key)
{
    const u64 (*rows)[4];
    if (table == 0ul) {
        rows = FM_subjectTable0;
    } else if (table == 1ul) {
        u32 active = __atomic_load_n(&FM_afTune.auto_subject_active, __ATOMIC_ACQUIRE);
        rows = active ? FM_subjectTable1Auto : FM_subjectTable1Stock;
    } else {
        return 0u;
    }
    if (col > 3u)
        return 0u;
    for (u32 i = 0u; rows[i][col] != 0xfffful; ++i) {
        if (rows[i][col] == key)
            return 1u;
    }
    return 0u;
}

/* Redirect value_map (0x01bd5ab8) lookups for settings 0x620..0x623 without touching .rodata,
 * and return a null map for any index past the table's last entry. The option counter
 * 0x02bf0338 loads value_map[id] without a bound, and the words after the table are not
 * pointers (0x253 follows at index 0xd81), so an unhooked read of a FUJIMOD setting ID
 * would be dereferenced. Uses only dead scratch registers x16, x17 plus out_reg. */
#define DEFINE_VALMAP_VENEER(name, out_reg, idx_w, stock_ldr, resume_hex) \
__attribute__((naked)) void name(void) \
{ \
    __asm__ volatile( \
        "cmp  " idx_w ", #" FM_TUNE_STR(XH2_VALUE_MAP_ENTRIES) "\n" \
        "b.lo 5f\n" \
        "mov  " out_reg ", #0\n" \
        "b    3f\n" \
        "5:\n" \
        "adrp x16, FM_afTune\n" \
        "add  x16, x16, :lo12:FM_afTune\n" \
        "ldr  w17, [x16, #0xa4]\n" \
        "cbz  w17, 1f\n" \
        "sub  w17, " idx_w ", #0x620\n" \
        "cmp  w17, #1\n" \
        "b.hi 2f\n" \
        "adrp " out_reg ", FM_afTuneAutoTypeValList\n" \
        "add  " out_reg ", " out_reg ", :lo12:FM_afTuneAutoTypeValList\n" \
        "b    3f\n" \
        "2:\n" \
        "cmp  w17, #3\n" \
        "b.hi 1f\n" \
        "adrp " out_reg ", FM_afTuneAutoQValList\n" \
        "add  " out_reg ", " out_reg ", :lo12:FM_afTuneAutoQValList\n" \
        "b    3f\n" \
        "1:\n" \
        stock_ldr "\n" \
        "3:\n" \
        "ldr  x16, 4f\n" \
        "br   x16\n" \
        ".balign 8\n" \
        "4: .quad " resume_hex "\n" \
    ); \
}

DEFINE_VALMAP_VENEER(FM_afTuneValmap1Veneer, "x5",  "w0",  "ldr x5, [x4, w0, uxtw #3]",  "0x012e67c0")
DEFINE_VALMAP_VENEER(FM_afTuneValmap2Veneer, "x22", "w19", "ldr x22, [x0, w19, sxtw #3]", "0x02a0239c")
DEFINE_VALMAP_VENEER(FM_afTuneValmap3Veneer, "x28", "w19", "ldr x28, [x0, w19, sxtw #3]", "0x02a02520")
DEFINE_VALMAP_VENEER(FM_afTuneValmap4Veneer, "x21", "w1",  "ldr x21, [x0, x1, lsl #3]",   "0x02a02634")
DEFINE_VALMAP_VENEER(FM_afTuneValmap5Veneer, "x1",  "w0",  "ldr x1, [x1, w0, uxtw #3]",   "0x02bf0344")

/* ---- Naked AArch64 veneers for surgical B hook sites -------------------- *
 * Each uses only dead scratch registers (x16, x17, plus site-local dead regs)
 * verified against the stock corpus disassembly. */

/* Site 0x0315945c (b 0x0315929c): restore full defocus via 0x03159470 when enabled. */
__attribute__((naked)) void FM_afTuneDemoteP4Veneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tst  w17, #0x40\n"             /* FM_AFTUNE_DEMOTE_P4 */
        "b.eq 1f\n"
        "ldr  w17, [x16, #0x30]\n"      /* demote_p4_restored */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x30]\n"
        "ldr  x16, 2f\n"                /* 0x03159470: mov x0,x19; bl 0x0314d6a0; b 0x031592a8 */
        "br   x16\n"
        "1:\n"
        "ldr  x16, 3f\n"                /* 0x0315929c: stock branch target */
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x03159470\n"
        "3: .quad 0x0315929c\n"
    );
}

/* Site 0x0316ff04 (ldrb w4, [x5]): read entry_a->head.slot_type [x1,#0] instead. */
__attribute__((naked)) void FM_afTunePass2LookupVeneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tst  w17, #0x80\n"             /* FM_AFTUNE_PASS2_LOOKUP */
        "b.eq 1f\n"
        "ldr  w4, [x1, #0]\n"           /* entry_a->head.slot_type */
        "cmp  w4, #9\n"                 /* bounds guard for 9-row table 0x038773f0 */
        "b.hs 1f\n"
        "ldrb w17, [x5]\n"
        "cmp  w4, w17\n"
        "b.eq 2f\n"
        "ldr  w17, [x16, #0x34]\n"      /* pass2_fixed */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x34]\n"
        "b    2f\n"
        "1:\n"
        "ldrb w4, [x5]\n"
        "2:\n"
        "ldr  x16, 3f\n"                /* 0x0316ff08 */
        "br   x16\n"
        ".balign 8\n"
        "3: .quad 0x0316ff08\n"
    );
}

/* Site 0x0313976c (add x2, x19, #0x1c in af_phase_prepass post_mode==1):
 * check grid center entry before scanning row-major from corner area[0].
 * Live inputs: x19 = S, w1 = F_COUNT (>= 1). Dead: x0, x2, x3, x4, x16, x17. */
__attribute__((naked)) void FM_afTunePrepassRescueVeneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tst  w17, #0x100\n"            /* FM_AFTUNE_PREPASS_CENTER */
        "b.eq 2f\n"
        /* Center index: 1 for 3x2 (6), 4 for 3x4 (12), else F_COUNT >> 1 (3->1, 9->4, 15->7, 25->12). */
        "lsr  w4, w1, #1\n"
        "cmp  w1, #6\n"
        "b.ne 1f\n"
        "mov  w4, #1\n"
        "b    3f\n"
        "1:\n"
        "cmp  w1, #12\n"
        "b.ne 3f\n"
        "mov  w4, #4\n"
        "3:\n"
        "mov  x3, #0x2cc\n"
        "umaddl x2, w4, w3, x19\n"      /* x19 + center * 0x2cc */
        "ldr  w3, [x2, #0x1c]\n"        /* entry[center].type */
        "cmp  w3, #2\n"
        "b.ne 2f\n"
        "ldr  w17, [x16, #0x38]\n"      /* prepass_center_rescued */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x38]\n"
        "ldr  x16, 4f\n"                /* 0x031397a0: write rescue to entry[w4] & return */
        "br   x16\n"
        "2:\n"
        "add  x2, x19, #0x1c\n"         /* displaced stock instruction */
        "ldr  x16, 5f\n"                /* 0x03139770: stock row-major loop */
        "br   x16\n"
        ".balign 8\n"
        "4: .quad 0x031397a0\n"
        "5: .quad 0x03139770\n"
    );
}

/* Site 0x03157ce8 (ldrb w2, [x20, #0xa52] in af_result_evaluate):
 * when prev->list_count == rec->list_count, also check grid_cols/grid_rows/subject_kind.
 * Live inputs: x19 = rec, x20 = prev, w1 = rec->list_count. Dead: w2, x16, x17. */
__attribute__((naked)) void FM_afTuneRebuildListVeneer(void)
{
    __asm__ volatile(
        "ldrb w2, [x20, #0xa52]\n"      /* displaced stock instruction */
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tst  w17, #0x200\n"            /* FM_AFTUNE_REBUILD_LIST */
        "b.eq 2f\n"
        "cmp  w2, w1\n"
        "b.ne 2f\n"                     /* already differs -> stock rebuilds */
        "ldrb w17, [x19, #0x0b]\n"      /* rec->grid_cols */
        "ldrb w2,  [x20, #0x0b]\n"      /* prev->grid_cols */
        "cmp  w17, w2\n"
        "b.ne 1f\n"
        "ldrh w17, [x19, #0x0c]\n"      /* rec->grid_rows | (rec->subject_kind << 8) */
        "ldrh w2,  [x20, #0x0c]\n"      /* prev->grid_rows | (prev->subject_kind << 8) */
        "cmp  w17, w2\n"
        "b.ne 1f\n"
        "mov  w2, w1\n"                 /* all equal -> restore w2 == w1 */
        "b    2f\n"
        "1:\n"
        "ldr  w17, [x16, #0x3c]\n"      /* rebuild_list_fixed */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x3c]\n"
        "eor  w2, w1, #1\n"             /* force w2 != w1 -> rebuild_list */
        "2:\n"
        "ldr  x16, 3f\n"                /* 0x03157cec */
        "br   x16\n"
        ".balign 8\n"
        "3: .quad 0x03157cec\n"
    );
}

/* Site 0x0315a948 (ldrb w0, [x20, #0xaaf] in af_result_update):
 * when rec->a6c is 3 (hold timer expired) or 4 (fast breakout) and prev->a66 == 1,
 * bypass the prev->target_reject > 1 re-reject check so hold cannot lock up on a stale bad prev.
 * Live inputs: x19 = rec, x20 = prev. Output: w0. Dead: x16, x17. */
__attribute__((naked)) void FM_afTuneHoldUnlockVeneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tbz  w17, #15, 1f\n"           /* FM_AFTUNE_HOLD_REJ2 */
        "ldrb w17, [x19, #0xa6c]\n"     /* rec->a6c */
        "sub  w17, w17, #3\n"
        "cmp  w17, #1\n"                /* 3 or 4? */
        "b.hi 1f\n"
        "ldrb w17, [x20, #0xa66]\n"     /* prev->a66 */
        "cmp  w17, #1\n"
        "b.ne 1f\n"
        "ldrb w0, [x20, #0xaaf]\n"      /* prev->target_reject */
        "cmp  w0, #1\n"
        "b.ls 2f\n"
        "ldr  w17, [x16, #0x60]\n"      /* hold_unlock_count */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x60]\n"
        "mov  w0, #0\n"
        "b    2f\n"
        "1:\n"
        "ldrb w0, [x20, #0xaaf]\n"      /* displaced stock instruction */
        "2:\n"
        "ldr  x16, 3f\n"                /* 0x0315a94c */
        "br   x16\n"
        ".balign 8\n"
        "3: .quad 0x0315a94c\n"
    );
}

/* Site 0x0315b4a8 (cmp w22, w24 in af_result_update classify_nonfallback_inactive_state):
 * when breaking out of hold (rec->a6c == 3 or 4, prev->a66 == 1), skip direct_reset / jumped
 * re-entry into a66 = 1 and jump straight to AF_INACTIVE_FOLLOWUP (0x0315b4f4).
 * Live inputs: x19 = rec, x20 = prev, w21..w25. Dead: x16, x17. */
__attribute__((naked)) void FM_afTuneHoldBreakoutVeneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tbz  w17, #15, 1f\n"           /* FM_AFTUNE_HOLD_REJ2 */
        "ldrb w17, [x19, #0xa6c]\n"     /* rec->a6c */
        "sub  w17, w17, #3\n"
        "cmp  w17, #1\n"                /* 3 or 4? */
        "b.hi 1f\n"
        "ldrb w17, [x20, #0xa66]\n"     /* prev->a66 */
        "cmp  w17, #1\n"
        "b.ne 1f\n"
        "ldr  w17, [x16, #0x64]\n"      /* hold_breakout_count */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x64]\n"
        "ldr  x16, 2f\n"                /* 0x0315b4f4: AF_INACTIVE_FOLLOWUP */
        "br   x16\n"
        "1:\n"
        "cmp  w22, w24\n"               /* displaced stock instruction (sets NZCV for 0x0315b4ac) */
        "ldr  x16, 3f\n"                /* 0x0315b4ac */
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x0315b4f4\n"
        "3: .quad 0x0315b4ac\n"
    );
}

/* Site 0x0315a164 (ldrb w1, [x19, #0xaa8] in af_result_update dispatch_reason):
 * when rec->target_reject >= 2 on a non-fallback tracking frame (sequence != 0, source_kind <= 6),
 * enter assign_hold (0x0315a17c, phase = 5) instead of driving backwards with vel = 0 on stale prev.
 * Live inputs: x19 = rec, x20 = prev. Output: w1 = rec->reason on normal path. Dead: x16, x17. */
__attribute__((naked)) void FM_afTuneRej2HoldVeneer(void)
{
    __asm__ volatile(
        "ldrb w1, [x19, #0xaa8]\n"      /* displaced stock instruction (reason) */
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tbz  w17, #15, 1f\n"           /* FM_AFTUNE_HOLD_REJ2 */
        "ldrb w17, [x19, #0xaaf]\n"     /* rec->target_reject */
        "cmp  w17, #2\n"
        "b.lo 1f\n"
        "ldrh w17, [x19, #0x0e]\n"      /* rec->sequence */
        "cbz  w17, 1f\n"
        "ldrb w17, [x19, #0x04]\n"      /* rec->source_kind */
        "cmp  w17, #6\n"
        "b.hi 1f\n"
        "ldrb w17, [x19, #0xa5a]\n"     /* rec->whole_area_fallback */
        "cbnz w17, 1f\n"
        "cmp  w1, #0x12\n"
        "b.eq 1f\n"
        "cmp  w1, #0x17\n"
        "b.eq 1f\n"
        "cmp  w1, #0x19\n"
        "b.eq 1f\n"
        "ldr  w17, [x16, #0x68]\n"      /* rej2_hold_count */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x68]\n"
        "ldr  x16, 2f\n"                /* 0x0315a17c: assign_hold */
        "br   x16\n"
        "1:\n"
        "ldr  x16, 3f\n"                /* 0x0315a168 */
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x0315a17c\n"
        "3: .quad 0x0315a168\n"
    );
}

/* Site 0x03172d6c (add x1, x1, #0x18 in af_history_merge_single_part_groups):
 * read companion class records[6] (+0xd8) instead of records[0] (+0x18).
 * Live input/output: x1. Dead: x16, x17. */
__attribute__((naked)) void FM_afTuneTrackMergeSlot6Veneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tbz  w17, #17, 1f\n"           /* FM_AFTUNE_TRACK_CHAIN */
        "ldr  w17, [x16, #0x70]\n"      /* track_merge_fixed */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x70]\n"
        "add  x1, x1, #0xd8\n"          /* records[6] = 0x18 + 6 * 0x20 */
        "b    2f\n"
        "1:\n"
        "add  x1, x1, #0x18\n"          /* displaced stock instruction */
        "2:\n"
        "ldr  x16, 3f\n"                /* 0x03172d70 */
        "br   x16\n"
        ".balign 8\n"
        "3: .quad 0x03172d70\n"
    );
}

/* Site 0x031738b4 (mul x2, x2, x10 in af_group_select_target merge relink):
 * guard level_pre (w2) < 10 and number_pre (w1) < 20 before clearing old_partner's
 * forward links, preventing the 0xff * 0x1588 out-of-bounds write past history.
 * Live inputs: w1 (number_pre), w2 (level_pre), x6 (0x110), x10 (0x1588). Dead: x16, x17. */
__attribute__((naked)) void FM_afTuneTrackOobGuardVeneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tbz  w17, #17, 1f\n"           /* FM_AFTUNE_TRACK_CHAIN */
        "cmp  w2, #10\n"                /* AF_TRACK_FRAME_MAX = 10 (catches 0xff) */
        "b.hs 2f\n"
        "cmp  w1, #20\n"                /* AF_TRACK_GROUP_MAX = 20 (catches 0xff) */
        "b.lo 1f\n"
        "2:\n"
        "ldr  w17, [x16, #0x74]\n"      /* track_oob_guarded */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x74]\n"
        "ldr  x16, 3f\n"                /* 0x031738cc: skip OOB write; x6/x10 already set */
        "br   x16\n"
        "1:\n"
        "mul  x2, x2, x10\n"            /* displaced stock instruction */
        "ldr  x16, 4f\n"                /* 0x031738b8 */
        "br   x16\n"
        ".balign 8\n"
        "3: .quad 0x031738cc\n"
        "4: .quad 0x031738b8\n"
    );
}

/* Site 0x031738e8 (ldrb w2, [sp, #0xa8] in af_group_select_target merge relink):
 * store frame-0 history index h (w4 & 0xff) as older->number_next instead of result best_group.
 * Live input: w4 (h). Output: w2. Dead: x16, x17. */
__attribute__((naked)) void FM_afTuneTrackNextIndexVeneer(void)
{
    __asm__ volatile(
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16, #0x00]\n"
        "tbz  w17, #17, 1f\n"           /* FM_AFTUNE_TRACK_CHAIN */
        "and  w2, w4, #0xff\n"          /* frame-0 index h */
        "ldr  w17, [x16, #0x78]\n"      /* track_next_fixed */
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x78]\n"
        "b    2f\n"
        "1:\n"
        "ldrb w2, [sp, #0xa8]\n"        /* displaced stock instruction (best_group) */
        "2:\n"
        "ldr  x16, 3f\n"                /* 0x031738ec */
        "br   x16\n"
        ".balign 8\n"
        "3: .quad 0x031738ec\n"
    );
}

/* ---- Trampoline and hook installation ----------------------------------- */

static int trampolineMatches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == TRAMPOLINE_LDR_X16 && slot[1] == TRAMPOLINE_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

static inline u64 trampolineAddress(u32 index)
{
    if (index < FM_TUNE_EXT_SLOT)
        return TRAMPOLINE_BASE + TRAMPOLINE_SIZE * index;
    if (index < FM_TUNE_EXT2_SLOT)
        return TRAMPOLINE_EXT_BASE + TRAMPOLINE_SIZE * (index - FM_TUNE_EXT_SLOT);
    return TRAMPOLINE_EXT2_BASE + TRAMPOLINE_SIZE * (index - FM_TUNE_EXT2_SLOT);
}

static void writeTrampoline(u32 index, u64 veneer)
{
    FM_FocusPatchResult *result = &FM_afTune.trampoline[index];
    const u64 address = trampolineAddress(index);
    volatile u32 *slot = (volatile u32 *)address;
    const u64 page = address & ~4095ul;

    result->word = 0;
    result->par = FM_FocusPatch_translate(page);
    if ((result->par & 1) || (result->par & 0x0000fffffffff000ul) != page) {
        result->result = FM_TRAMPOLINE_NOT_WRITABLE;
        return;
    }
    if (trampolineMatches(slot, veneer)) {
        result->word = slot[0];
        result->result = FM_TRAMPOLINE_ALREADY_WRITTEN;
        return;
    }
    for (int i = 0; i < 4; i++) {
        if (slot[i] != 0) {
            result->word = slot[i];
            result->result = FM_TRAMPOLINE_SLOT_NOT_ZERO;
            return;
        }
    }
    slot[0] = TRAMPOLINE_LDR_X16;
    slot[1] = TRAMPOLINE_BR_X16;
    slot[2] = (u32)veneer;
    slot[3] = (u32)(veneer >> 32);
    FM_FocusPatch_syncCode(address, TRAMPOLINE_SIZE);
    result->word = slot[0];
    result->result = trampolineMatches(slot, veneer) ? FM_TRAMPOLINE_WRITTEN : FM_TRAMPOLINE_WRITE_FAILED;
}

int FM_FocusTune_start(u32 ticks, const void *services)
{
    (void)ticks;
    FM_afTune.starts++;
    /* Untethered SD-card boot passes non-NULL services; USB xh2_reload passes NULL. */
    if (services != 0) {
        if (FM_afTune.flags == 0u)
            FM_afTune.flags = FM_AFTUNE_UNTETHERED_DEFAULT;
        __atomic_store_n(&FM_afTune.auto_subject_active, 1u, __ATOMIC_RELEASE);
    }

    const struct {
        u64 site;
        u32 old;
        u32 link;
        u64 veneer;
    } specs[FM_TUNE_SITES] = {
        {SITE_RECT_MEMCMP,  OLD_RECT_MEMCMP,  1u, (u64)FM_afTuneRectMemcmpVeneer},
        {SITE_PREDICT,      OLD_PREDICT,      1u, (u64)FM_afTunePredictVeneer},
        {SITE_DEFOCUS_519F, OLD_DEFOCUS_519F, 1u, (u64)FM_afTuneDefocus519fVeneer},
        {SITE_DEMOTE_P4,    OLD_DEMOTE_P4,    0u, (u64)FM_afTuneDemoteP4Veneer},
        {SITE_PASS2_LOOKUP, OLD_PASS2_LOOKUP, 0u, (u64)FM_afTunePass2LookupVeneer},
        {SITE_PREPASS,      OLD_PREPASS,      0u, (u64)FM_afTunePrepassRescueVeneer},
        {SITE_REBUILD_LIST, OLD_REBUILD_LIST, 0u, (u64)FM_afTuneRebuildListVeneer},
        {SITE_PAF60_10109,  OLD_PAF60_10109,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_PAF120_57D8,  OLD_PAF120_57D8,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_MOTOR_5A61,   OLD_MOTOR_5A61,   1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_GRID_COLS,    OLD_GRID_COLS,    1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_GRID_ROWS,    OLD_GRID_ROWS,    1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_EYE_512B,     OLD_EYE_512B,     1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_EYE_512C,     OLD_EYE_512C,     1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_EYE_512D,      OLD_EYE_512D,      1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_EYE_5135,      OLD_EYE_5135,      1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_PAF_CAP_11571, OLD_PAF_CAP_11571, 1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_PAF_WT_1159E,  OLD_PAF_WT_1159E,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_HONEST_514A,   OLD_HONEST_514A,   1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_HONEST_5149,   OLD_HONEST_5149,   1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_HOLD_UNLOCK,   OLD_HOLD_UNLOCK,   0u, (u64)FM_afTuneHoldUnlockVeneer},
        {SITE_HOLD_BREAKOUT, OLD_HOLD_BREAKOUT, 0u, (u64)FM_afTuneHoldBreakoutVeneer},
        {SITE_REJ2_HOLD,     OLD_REJ2_HOLD,     0u, (u64)FM_afTuneRej2HoldVeneer},
        {SITE_TRACK_SLOT6,   OLD_TRACK_SLOT6,   0u, (u64)FM_afTuneTrackMergeSlot6Veneer},
        {SITE_TRACK_OOB,     OLD_TRACK_OOB,     0u, (u64)FM_afTuneTrackOobGuardVeneer},
        {SITE_TRACK_NEXT,    OLD_TRACK_NEXT,    0u, (u64)FM_afTuneTrackNextIndexVeneer},
        {SITE_SLEW_FINALIZE,  OLD_SLEW_FINALIZE,  1u, (u64)FM_afTuneSlewLimitVeneer},
        {SITE_SLEW_BUSY,      OLD_SLEW_BUSY,      1u, (u64)FM_afTuneSlewLimitVeneer},
        {SITE_ASSOC_DEPTH_1,  OLD_ASSOC_DEPTH_1,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_ASSOC_DEPTH_2,  OLD_ASSOC_DEPTH_2,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_ASSOC_DEPTH_3,  OLD_ASSOC_DEPTH_3,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_ASSOC_DEPTH_4,  OLD_ASSOC_DEPTH_4,  1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_EYE_HYST_209E8, OLD_EYE_HYST_209E8, 1u, (u64)FM_afTuneConfigOverrideVeneer},
        {SITE_WAIT_TIMEOUT,   OLD_WAIT_TIMEOUT,   1u, (u64)FM_afTuneConfigHwordVeneer},
        {SITE_WAIT_SCALE_W,   OLD_WAIT_SCALE_W,   1u, (u64)FM_afTuneConfigHwordVeneer},
        {SITE_WAIT_SCALE_H,   OLD_WAIT_SCALE_H,   1u, (u64)FM_afTuneConfigHwordVeneer},
        {SITE_SELECT_TARGET,    OLD_SELECT_TARGET,    1u, (u64)FM_afTuneSelectTargetVeneer},
        {SITE_SLOT_MODE_MAP,    OLD_SLOT_MODE_MAP,    0u, (u64)FM_afTuneSlotModeVeneer},
        {SITE_SUBJECT_CONVERT,  OLD_SUBJECT_CONVERT,  0u, (u64)FM_afTuneSubjectConvertVeneer},
        {SITE_SUBJECT_CONTAINS, OLD_SUBJECT_CONTAINS, 0u, (u64)FM_afTuneSubjectContainsVeneer},
        {SITE_VALMAP_1,         OLD_VALMAP_1,         0u, (u64)FM_afTuneValmap1Veneer},
        {SITE_VALMAP_2,         OLD_VALMAP_2,         0u, (u64)FM_afTuneValmap2Veneer},
        {SITE_VALMAP_3,         OLD_VALMAP_3,         0u, (u64)FM_afTuneValmap3Veneer},
        {SITE_VALMAP_4,         OLD_VALMAP_4,         0u, (u64)FM_afTuneValmap4Veneer},
        {SITE_VALMAP_5,         OLD_VALMAP_5,         0u, (u64)FM_afTuneValmap5Veneer},
        {SITE_DEFOCUS_519F_FIRST,   OLD_DEFOCUS_519F_FIRST,   1u, (u64)FM_afTuneDefocus519fVeneer},
    };

    for (u32 i = 0; i < FM_TUNE_SITES; i++) {
        writeTrampoline(i, specs[i].veneer);
        u32 tr = FM_afTune.trampoline[i].result;
        if (tr == FM_TRAMPOLINE_WRITTEN || tr == FM_TRAMPOLINE_ALREADY_WRITTEN) {
            const FM_FocusPatchHook hook = {
                specs[i].site,
                trampolineAddress(i),
                specs[i].old,
                specs[i].link,
            };
            FM_FocusPatch_apply(&hook, &FM_afTune.hook[i]);
        }
    }
    /* In untethered SD-card mode, attach SHOOTING SETTING > FUJIMOD (AF-C TUNING + SUBJECT MODEL)
     * and arm the DV720 slot-0 + Performance/Subject-AE hooks. */
    if (services != 0) {
        (void)FM_FocusDetector_start(ticks, services);
        FM_CfgGuard_start();
        FM_FocusPoint_start();
        FM_PerfAe_start();
        FM_BifAction_start();
        FM_ShootAssist_start();
        FM_CineOverlay_start();
        FM_Persist_enableUntethered();
        (void)FM_FocusTune_attachMenu();
    }
    return 0;
}

int FM_FocusTune_currentPreset(u32 context)
{
    (void)context;
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED) & ~FM_AFTUNE_EXTRA_MASK;
    for (u32 i = 0u; i < FM_AFTUNE_PRESET_COUNT; ++i) {
        if (flags == FM_afTunePresetFlags[i])
            return (int)i;
    }
    return flags ? (int)FM_AFTUNE_PRESET_ADAPTIVE : (int)FM_AFTUNE_PRESET_OFF;
}

int FM_FocusTune_applyPreset(u32 context, u32 preset)
{
    (void)context;
    if (preset >= FM_AFTUNE_PRESET_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = FM_afTunePresetFlags[preset] | (prev & FM_AFTUNE_EXTRA_MASK);
    u32 next_db = (preset == FM_AFTUNE_PRESET_VIDEO_SMOOTH) ? VIDEO_SMOOTH_RECT_DEADBAND_PX : 0u;
    __atomic_store_n(&FM_afTune.rect_deadband, next_db, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    return prev != next;
}

int FM_FocusTune_currentOption(u32 bit)
{
    if ((bit & ~FM_AFTUNE_EXTRA_MASK) != 0u || bit == 0u)
        return 0;
    return (__atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED) & bit) != 0u ? 1 : 0;
}

int FM_FocusTune_applyOption(u32 bit, u32 enabled)
{
    if ((bit & ~FM_AFTUNE_EXTRA_MASK) != 0u || bit == 0u)
        return 0;
    /* Wait-free load + release store: menu UI thread is the sole flags writer, avoiding
     * AArch64 LDXR/STLXR exclusive loops on shared cache lines. */
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = enabled ? (prev | bit) : (prev & ~bit);
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    if (bit == FM_AFTUNE_FAST_CTRL && prev != next)
        FM_PerfAe_onFastControlsChanged(enabled ? 1u : 0u);
    return prev != next;
}

int FM_FocusTune_currentSmooth(u32 context)
{
    (void)context;
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    return (int)((flags & FM_AFTUNE_SMOOTH_MASK) >> FM_AFTUNE_SMOOTH_SHIFT);
}

int FM_FocusTune_applySmooth(u32 context, u32 mode)
{
    (void)context;
    if (mode > 3u)
        return 0;
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = (prev & ~FM_AFTUNE_SMOOTH_MASK) | ((mode << FM_AFTUNE_SMOOTH_SHIFT) & FM_AFTUNE_SMOOTH_MASK);
    slewValid = 0u;
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    return prev != next;
}

int FM_FocusTune_currentLock(u32 context)
{
    (void)context;
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 mode = (flags & FM_AFTUNE_LOCK_MASK) >> FM_AFTUNE_LOCK_SHIFT;
    return (mode > 2u) ? 2 : (int)mode;
}

int FM_FocusTune_applyLock(u32 context, u32 mode)
{
    (void)context;
    if (mode > 2u)
        return 0;
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = (prev & ~FM_AFTUNE_LOCK_MASK) | ((mode << FM_AFTUNE_LOCK_SHIFT) & FM_AFTUNE_LOCK_MASK);
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    return prev != next;
}

int FM_FocusTune_currentSwitch(u32 context)
{
    (void)context;
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    return (int)((flags & FM_AFTUNE_SWITCH_MASK) >> FM_AFTUNE_SWITCH_SHIFT);
}

int FM_FocusTune_applySwitch(u32 context, u32 mode)
{
    (void)context;
    if (mode > 3u)
        return 0;
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = (prev & ~FM_AFTUNE_SWITCH_MASK) | ((mode << FM_AFTUNE_SWITCH_SHIFT) & FM_AFTUNE_SWITCH_MASK);
    u32 rseq = __atomic_load_n(&switchResetSeq, __ATOMIC_RELAXED);
    __atomic_store_n(&switchResetSeq, rseq + 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    return prev != next;
}

int FM_FocusTune_currentPowerOsd(u32 context)
{
    (void)context;
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 mode = (flags & FM_AFTUNE_POWER_MASK) >> FM_AFTUNE_POWER_SHIFT;
    return (mode > 2u) ? 2 : (int)mode;
}

int FM_FocusTune_applyPowerOsd(u32 context, u32 mode)
{
    (void)context;
    if (mode > 2u)
        return 0;
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = (prev & ~FM_AFTUNE_POWER_MASK) | ((mode << FM_AFTUNE_POWER_SHIFT) & FM_AFTUNE_POWER_MASK);
    if (prev != next)
        FM_PowerOsd_reset();
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    return prev != next;
}

int FM_FocusTune_currentSubjectAe(u32 context)
{
    (void)context;
    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 mode = (flags & FM_AFTUNE_SUBJ_AE_MASK) >> FM_AFTUNE_SUBJ_AE_SHIFT;
    return (mode > 2u) ? 2 : (int)mode;
}

int FM_FocusTune_applySubjectAe(u32 context, u32 mode)
{
    (void)context;
    if (mode > 2u)
        return 0;
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    u32 next = (prev & ~FM_AFTUNE_SUBJ_AE_MASK) | ((mode << FM_AFTUNE_SUBJ_AE_SHIFT) & FM_AFTUNE_SUBJ_AE_MASK);
    __atomic_store_n(&FM_afTune.flags, next, __ATOMIC_RELEASE);
    return prev != next;
}

u32 FM_FocusTune_rawFlags(void)
{
    return __atomic_load_n(&FM_afTune.flags, __ATOMIC_ACQUIRE);
}

void FM_FocusTune_setRawFlags(u32 flags)
{
    u32 prev = __atomic_load_n(&FM_afTune.flags, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_afTune.flags, flags, __ATOMIC_RELEASE);
    if (((prev ^ flags) & FM_AFTUNE_FAST_CTRL) != 0u)
        FM_PerfAe_onFastControlsChanged((flags & FM_AFTUNE_FAST_CTRL) != 0u ? 1u : 0u);
}

u32 FM_FocusTune_rawRectDeadband(void)
{
    return __atomic_load_n(&FM_afTune.rect_deadband, __ATOMIC_ACQUIRE);
}

void FM_FocusTune_setRawRectDeadband(u32 pixels)
{
    __atomic_store_n(&FM_afTune.rect_deadband, pixels, __ATOMIC_RELEASE);
}

int FM_FocusTune_event(u32 id, u32 param, u32 ticks)
{
    FM_ShootAssist_event(id, ticks);
    if (FM_BifAction_event(id, param, ticks))
        return 1;

    (void)param;
    u32 masked = id & 0xfffff3ffu;
    u32 phase = (masked < 0x6000u) ? (id & 0xc00u) : 0u; /* 0=press, 0x400=repeat, 0x800=release */

    if (switchConsumedKey != 0u && masked == switchConsumedKey) {
        if (phase == 0x800u) {
            switchConsumedKey = 0u;
            return 1;
        }
        if (phase == 0x400u)
            return 1;
    }

    u32 flags = __atomic_load_n(&FM_afTune.flags, __ATOMIC_ACQUIRE);
    u32 sw_mode = (flags & FM_AFTUNE_SWITCH_MASK) >> FM_AFTUNE_SWITCH_SHIFT;
    if (sw_mode == 0u || phase != 0u)
        return 0;

    s32 dir = 0;
    if (sw_mode == 1u && masked == XH2_KEY_STICK_PUSH)
        dir = 1;
    else if (sw_mode == 2u && masked == XH2_KEY_STICK_LEFT)
        dir = -1;
    else if (sw_mode == 2u && masked == XH2_KEY_STICK_RIGHT)
        dir = 1;
    else if (sw_mode == 3u && masked == XH2_KEY_AEL)
        dir = 1;
    else
        return 0;

    /* Live-View + multi-subject guard: never intercept inside Menu, Playback, or < 2 subjects. */
    if (*(const volatile u32 *)XH2_UI_MODE_ADDR != XH2_UI_MODE_REC)
        return 0;
    if (*(const volatile u32 *)XH2_MENU_ACTIVE_ADDR != 0u)
        return 0;
    u32 last_tick = __atomic_load_n(&switchLastTick, __ATOMIC_ACQUIRE);
    if ((u32)(ticks - last_tick) > XH2_SWITCH_HEARTBEAT_TICKS)
        return 0;
    if (__atomic_load_n(&switchLastCount, __ATOMIC_ACQUIRE) < 2u)
        return 0;

    switchReqDir = dir;
    u32 seq = __atomic_load_n(&switchReqSeq, __ATOMIC_RELAXED);
    __atomic_store_n(&switchReqSeq, seq + 1u, __ATOMIC_RELEASE);
    FM_afTune.switch_presses++;
    switchConsumedKey = masked;
    return 1;
}

int FM_FocusTune_idle(u32 ticks)
{
    FM_afTune.idles++;
    FM_BifAction_idle(ticks);
    FM_ShootAssist_idle(ticks);
    FM_CineOverlay_idle(ticks);
    FM_Persist_idle(ticks);
    int power_on = FM_FocusTune_currentPowerOsd(0u) != 0;
    int boxes_on = FM_FocusTune_currentOption(FM_AFTUNE_SUBJ_BOXES) != 0;
    if (power_on || boxes_on)
        FM_PowerOsd_tryInstall();
    if (power_on) {
        FM_PowerOsd_poll(ticks);
        return 250; /* 4 Hz exact-step SPI2 poll (reg 0x30 + reg 0x03) while POWER OSD active */
    }
    return 500; /* 2 Hz idle wakeup on UI task 1 (zero SPI2 work when POWER OSD == OFF) */
}
