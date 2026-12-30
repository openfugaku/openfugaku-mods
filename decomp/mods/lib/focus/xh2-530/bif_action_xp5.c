/* X-H2 5.30 Birding & Action Still-Shooting Suite (BIF Core + Distant Bird / Pre-Shot Pack):
 *
 *   1. Universal Software Focus Limiter (FOCUS LIMITER = 0xd84):
 *      Hooks af_drive_limits_compute tail (0x015489f8, bl af_drive_limits_finish 0x01548808),
 *      the single universal choke point feeding all 18 AF range consumers (PAF targets,
 *      far-defocus sweeps, af_target_clamp_to_limits, CDAF). Works on 100% of XF and
 *      third-party lenses (Sigma, Tamron, Viltrox, adapters):
 *        - 5M - INF / 10M - INF: uses stock lens_distance_code_to_position (0x01547724)
 *          with millimeter distance codes (5000 / 10000 mm, 65535 = INF) when calibrated
 *          (lens_calibration_enabled 0x01547090 == 1), falling back to far 50% / 30% of
 *          the lens's native encoder span on uncalibrated lenses.
 *        - HERE - INF / NEAR - HERE: snapshots live lens_current_position() (0x02297b04)
 *          on selection and clamps [lo=FAR/INF, hi=NEAR/MFD] directly in native s16 pulses.
 *
 *   2. Full-range search for a subject too blurred to measure (FOCUS SEARCH = 0xd85):
 *      Runtime-reversible RAM cfgdata overrides via *(u8 **)0x020c1458 plus two BL hooks
 *      in af_phase_results_apply (0x02fcdb0c, 0x02fce254):
 *        - 0x1156a: 10 -> 255 (Infinity-First seek instead of stock MFD-first sweep)
 *        - 0x10b41 / 0x10b42: 110 -> 255 (remove extra seek motor speed throttle)
 *        - 0x10b5a / 0x10b5b: 50 -> 120 (exit blind seek into PAF immediately on lock)
 *        - 0x11569: 6 -> 2 (2-pass hunt bailout instead of 6 full-range sweeps)
 *        - 0x10b70: 2 -> 3 (enable seek for both key variants in AF-C mode 6)
 *        - 0x4f8d: 60 -> 20 (a held AF-C press may seek after 20 records without a reading:
 *          single stray readings kept 60 from being reached)
 *        - Rule 1 (SITE_SEARCH_WANTED): during an AF-C search, require at least one active
 *          AF area in af_result_current() (excluding whole-area slot 0x75) to have a reading
 *          before ending or reversing the search; when one does, use the search frame target.
 *        - Rule 2 (SITE_SEARCH_SET_TARGET): when an AF-C search ends with a reading, call
 *          af_ctl_set_lens_target() in mode 0 so the lens drives to the search frame target
 *          instead of returning to the rejected record's stale target.
 *
 *   3. Remove Stock DV720 Burst Throttle & Idle Slot-1 Drops (DV720 BURST = 0xd86):
 *      Runtime-reversible RAM cfgdata overrides on 0x15d01..0x15d41 (0 trampolines):
 *      eliminates stock Mode-4 50% burst throttle (0x80/0x40 -> 100% Slot-0) and
 *      Modes 0-2/5 12.5% idle Slot-1 drops (0xefefefef -> 0xffffffff).
 *
 *   4. BIF Predictor Uncapping (BIF PREDICT = 0xd87):
 *      Runtime-reversible RAM cfgdata overrides (0x515d: 1->0 allow quadratic parabola
 *      on banks/reversals; 0x5152: 25->11 shrink stale 250 ms window to 110 ms for 60 Hz;
 *      0x4f66: 6->4 faster trend ramp-up) plus existing SITE_SLEW_* half-step bypass
 *      (when FOCUS SMOOTH == OFF) and Electronic-Shutter horizon trim in SITE_PREDICT.
 *
 *   5. DV720 2x Dynamic Pan-Zoom Tele-Crop (DV720 TELE-CROP = 0xd88):
 *      Hooks af_subject_frame_post send site (0x0316df2c, bl 0x0316b530) — the single
 *      atomic upstream source of truth feeding BOTH hardware movrsz (0x0316d810) AND
 *      af_nms_and_select (0x031745d0) so output boxes auto-remap to full-frame 640x480!
 *      Also lowers min-box-size (0x209ec/0x209ed: 2->1) so tiny distant birds survive.
 *        - 2X TRACK: pans 2x crop around the active tracked subject; while searching,
 *          runs 3 zoomed center frames + 1 wide full-frame scan (45 Hz zoom + 15 Hz wide).
 *        - 2X ALWAYS: continuous 2x crop centered on tracked subject or frame center.
 *
 *   6. Pre-Shot ES Expanded Pre-Roll (PRE-SHOT ROLL = 0xd89):
 *      Runtime-reversible RAM cfgdata overrides on cfg[0x1b6..0x1bd], the Pre-Shot ring
 *      depth in frames for each burst rate: 0x02e1a7c4 picks the key from the rate at
 *      +0x3a70, and 0x014edc48 reads the same keys for the frames-remaining figure. Stock
 *      holds 1.0 s of frames; 2.0 SEC and 3.0 SEC hold that many seconds, at most 60 frames.
 *      Once the ring holds that many frames (0x02e22310 returns 10 at 0x02e22570),
 *      0x02e22628 releases the oldest. No stock check that ties the value to buffer memory
 *      was found, and the depth a camera reaches has not been measured.
 *
 *   7. Instant Birding Recall Hold (BIRD RECALL = 0xd8a):
 *      Momentary "Recall Custom Hold" on AE-L (0x2026), AF-ON (0x2029, pass-through so
 *      AF-ON still drives autofocus!), or Focus Stick Push (0x0043). Snapshots current
 *      FujiMod flags + BIF toggles and engages full BIF Action Turbo. While it is held the
 *      stock settings FACEDETECT 0x618, DETECT_SUBJECT 0x620 and DETECT_STATUS 0x624 (and
 *      their movie twins at +1) read as face detection OFF, subject detection ON, BIRD,
 *      and stock's own resync 0x0132ffc8 recomputes the engine's detect mask from them.
 *      No stock setting is stored; release drops the override and resyncs again.
 *
 * Trampolines occupy 0x03196dc0..0x03196ddf (slots 0..1) and 0x031968d0..0x031968ef
 * (slots 2..3), clear of perf_ae, core, and cfg_guard. 100% RAM-only, -mgeneral-regs-only, wait-free.
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef uint64_t u64;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint16_t u16;
typedef int16_t  s16;
typedef uint8_t  u8;

/* ---- Verified xh2-530 addresses & stock words --------------------------- */
#define BIF_TRAMP_BASE            0x03196dc0ul
#define BIF_TRAMP_EXT_BASE        0x031968d0ul
#define BIF_TRAMP_EXT_INDEX       2u
#define BIF_TRAMP_SIZE            16ul
#define BIF_TRAMP_LDR_X16         0x58000050u
#define BIF_TRAMP_BR_X16          0xd61f0200u
#define BIF_HOOK_COUNT            4u

#define SITE_DRIVE_LIMITS         0x015489f8ul
#define OLD_DRIVE_LIMITS          0x97ffff84u /* bl 0x01548808 (af_drive_limits_finish) */

#define SITE_SUBJ_FRAME_POST      0x0316df2cul
#define OLD_SUBJ_FRAME_POST       0x97fff581u /* bl 0x0316b530 (subjdc post msg 0x19e1) */

#define SITE_SEARCH_WANTED        0x02fcdb0cul
#define OLD_SEARCH_WANTED         0x9795defdu /* bl 0x01545700 (lens_code_correct in af_phase_results_apply) */

#define SITE_SEARCH_SET_TARGET    0x02fce254ul
#define OLD_SEARCH_SET_TARGET     0x97ffed02u /* bl 0x02fc965c (af_ctl_set_lens_target in af_phase_results_apply) */

#define XH2_FN_DRIVE_LIMITS_FIN   0x01548808ul
#define XH2_FN_SUBJ_POST_MSG      0x0316b530ul
#define XH2_FN_LENS_CAL_ENABLED   0x01547090ul
#define XH2_FN_KERNEL_GET_TICK    0x014cf678ul
#define XH2_FN_LENS_CODE_CORRECT  0x01545700ul
#define XH2_FN_SET_LENS_TARGET    0x02fc965cul
#define XH2_FN_AF_RESULT_CURRENT  0x0314c8e0ul
/* Stock settings -> engine inputs resync. UI handlers call it with 0 after they change a
 * setting (0x02bbceb8, 0x02bbce84); it runs 0x0132c620, which recomputes the subject
 * detect mask in 0x01319688 from settings 0x618/0x61c/0x620/0x624. */
#define XH2_FN_SETTINGS_RESYNC    0x0132ffc8ul

#define XH2_AF_PHASE_WORD_ADDR    0x04c429d0ul /* 0 = PHASE_DONE, 1 = PHASE_SEEK */
#define XH2_AF_MODE_WORD_ADDR     0x04c425dcul /* 0/7 = AF-S/start, 6 = AF-C */
#define XH2_AF_PHASE_HEAD_ADDR    0x04cdbaacul /* +0: u32 kind (<2 = reading), +4: s16 target */

#define XH2_CFGDATA_PTR_ADDR      0x020c1458ul /* u8 *cfgdata (0x7e0000 B RAM buffer) */
#define XH2_CFGDATA_SIZE          0x007e0000u
#define XH2_LENS_POS_ADDR         0x02297b04ul /* s16 g_lens_focus_position (larger = NEAR) */
#define XH2_UI_MODE_ADDR          0x026b8860ul /* 3 = Live View REC */
#define XH2_UI_MODE_REC           3u
#define XH2_MENU_ACTIVE_ADDR      0x024303d8ul /* 0 = no menu overlay */

/* The ids the camera sends for the physical controls (
 * scanner table 0x018cae70: input 0x28 -> 0x43, 0x12 -> 0x2029, 0x13 -> 0x2026). The debug key
 * name AF-ON is 0x2012, which no physical input produces. */
#define XH2_KEY_STICK_PUSH        0x0043u
#define XH2_KEY_AFON              0x2029u
#define XH2_KEY_AEL               0x2026u

/* Raw values from the stock value tables 0x01758930 (0x618), 0x017579b0 (0x620) and
 * 0x01757980 (0x624). Each has a movie twin at +1, which 0x01319688 reads in movie mode. */
#define XH2_SETP_FACEDETECT       0x0618u /* 1=ON, 0=OFF; subject detection is used only when OFF */
#define XH2_SETP_DETECT_TYPE      0x0620u /* 0=Animal, 1=Bird, 2=Car, 3=Bike, 4=Plane, 5=Train */
#define XH2_SETP_DETECT_STATUS    0x0624u /* 0=ON, 1=OFF */
#define XH2_DETECT_TYPE_BIRD      1

#define TELE_TRACK_STALE_TICKS    45u /* 450 ms at 100 Hz tick */

enum {
    BIF_TRAMP_WRITTEN = 1,
    BIF_TRAMP_NOT_WRITABLE,
    BIF_TRAMP_SLOT_NOT_ZERO,
    BIF_TRAMP_ALREADY_WRITTEN,
    BIF_TRAMP_WRITE_FAILED,
};

/* Mode enums matching menu rows in af_tune_menu_xp5.c. */
enum {
    LIMITER_OFF = 0,
    LIMITER_5M_INF,
    LIMITER_10M_INF,
    LIMITER_HERE_INF,
    LIMITER_NEAR_HERE,
    LIMITER_MODE_COUNT,
};

enum {
    TELE_CROP_OFF = 0,
    TELE_CROP_2X_TRACK,
    TELE_CROP_2X_ALWAYS,
    TELE_CROP_MODE_COUNT,
};

enum {
    PRESHOT_STOCK = 0,
    PRESHOT_2S,
    PRESHOT_3S,
    PRESHOT_MODE_COUNT,
};

enum {
    RECALL_OFF = 0,
    RECALL_AEL_HOLD,
    RECALL_AFON_HOLD,
    RECALL_STICK_HOLD,
    RECALL_MODE_COUNT,
};

/* ---- Exported state (inspectable over USB / tests) ---------------------- */
struct FM_BifAction {
    u32 installed;            /* +0x00 */
    u32 limiter_mode;         /* +0x04 */
    s32 limiter_ref_pos;      /* +0x08 (s16 lens encoder snapshot for HERE-INF / NEAR-HERE) */
    u32 limiter_clamped;      /* +0x0c */
    u32 focus_search_on;      /* +0x10 */
    u32 dv720_burst_on;       /* +0x14 */
    u32 bif_predict_on;       /* +0x18 */
    u32 tele_crop_mode;       /* +0x1c */
    u32 tele_crop_applied;    /* +0x20 */
    u32 preshot_mode;         /* +0x24 */
    u32 recall_mode;          /* +0x28 */
    u32 recall_active;        /* +0x2c (0=off, 1=bird, 2=portrait) */
    u32 recall_triggers;      /* +0x30 */
    u32 cfg_writes;           /* +0x34 */
    u32 portrait_recall_mode; /* +0x38 */
    u32 recall_resyncs;       /* +0x3c: stock settings resyncs requested by recall hold and release */
    FM_FocusPatchResult hook[BIF_HOOK_COUNT];
    FM_FocusPatchResult trampoline[BIF_HOOK_COUNT];
    u32 limiter_ref_outside;  /* HERE limits left at stock because the stored position is outside the lens's travel */
    u32 search_stray_ignored; /* AF-C search cycles where a non-area frame reading was ignored */
    u32 search_target_applied;/* AF-C search endings driven to the search frame target instead of stale record */
};

struct FM_BifAction FM_bifAction;

/* ---- Runtime cfgdata save/restore tables -------------------------------- */
static const u32 seekCfgKeys[] = {
    0x1156au, /* seek direction threshold (10 -> 255: Infinity-First) */
    0x10b41u, /* seek motor speed cap A (110 -> 255: full speed) */
    0x10b42u, /* seek motor speed cap B (110 -> 255: full speed) */
    0x10b5au, /* seek early PAF exit A (50 -> 120) */
    0x10b5bu, /* seek early PAF exit B (50 -> 120) */
    0x11569u, /* seek retry count (6 -> 2) */
    0x10b70u, /* AF-C mode 6 seek enable bitmask (2 -> 3) */
    0x04f8du, /* AF-C records without a reading before a seek may start (60 -> 20) */
};
static const u8 seekCfgOnVals[] = {255u, 255u, 255u, 120u, 120u, 2u, 3u, 20u};
static u8 seekCfgSaved[sizeof(seekCfgKeys) / sizeof(seekCfgKeys[0])];
static u8 seekCfgSavedValid;

/* 5 DV720 scheduler entries at 0x15d01, 0x15d0e, 0x15d1b, 0x15d28, 0x15d35 (13 bytes each).
 * Layout per entry: [0]=period, [1..4]=slot0 mask, [5..8]=slot1 mask, [9..12]=slot2 mask. */
#define DV720_SCHED_BASE   0x15d01u
#define DV720_SCHED_STRIDE 13u
#define DV720_SCHED_MODES  5u
#define DV720_SCHED_BYTES  (DV720_SCHED_STRIDE * DV720_SCHED_MODES)
static u8 dv720SchedSaved[DV720_SCHED_BYTES];
static u8 dv720SchedSavedValid;

static const u32 predictCfgKeys[] = {
    0x0515du, /* quadratic vertex rejection enable (1 -> 0: allow parabola on banks) */
    0x05152u, /* trend min window x10 ms (25=250 ms -> 11=110 ms for 60 Hz PAF) */
    0x04f66u, /* trend min sample count (6 -> 4) */
};
static const u8 predictCfgOnVals[] = {0u, 11u, 4u};
static u8 predictCfgSaved[sizeof(predictCfgKeys) / sizeof(predictCfgKeys[0])];
static u8 predictCfgSavedValid;

static const u32 minBoxCfgKeys[] = {0x209ecu, 0x209edu};
static u8 minBoxCfgSaved[2];
static u8 minBoxCfgSavedValid;

/* Pre-Shot ES ring depth cfg[0x1b6..0x1bd], one key per burst rate. Stock holds one second
 * of frames, [8, 10, 11, 15, 20, 30, 40, 13], which gives the rates in frames per second.
 * Each row below is stock x seconds, at most 60 frames. */
#define PRESHOT_CFG_BASE  0x001b6u
#define PRESHOT_CFG_COUNT 8u
static const u8 preshotVals2s[PRESHOT_CFG_COUNT] = {16u, 20u, 22u, 30u, 40u, 60u, 60u, 26u};
static const u8 preshotVals3s[PRESHOT_CFG_COUNT] = {24u, 30u, 33u, 45u, 60u, 60u, 60u, 39u};
static u8 preshotSaved[PRESHOT_CFG_COUNT];
static u8 preshotSavedValid;

static u32 teleSearchCounter;
static u32 teleFullX;
static u32 teleFullY;
static u32 teleFullW;
static u32 teleFullH;

/* Recall snapshot state (sole writer: UI task 1 in event/idle). */
static u32 recallSavedFlags;
static u32 recallSavedSeek;
static u32 recallSavedBurst;
static u32 recallSavedPredict;
static u32 recallSavedTele;
static u32 recallSavedRectDeadband;
static u32 recallConsumedKey;
static u32 recallActiveKey;

static inline volatile u8 *cfgdata_base(void)
{
    volatile u8 *base = *(volatile u8 *const volatile *)XH2_CFGDATA_PTR_ADDR;
    return base;
}

/* ---- Config flash save guard (xp5_cfg_guard.c) --------------------------- */

static void reapply_seek_cfg(void);
static void reapply_dv720_burst_cfg(void);
static void reapply_predict_cfg(void);
static void reapply_min_box_cfg(void);
static void reapply_preshot_cfg(void);

static const FM_CfgGuardRange seekCfgGuard = {
    seekCfgKeys, 0u, (u32)(sizeof(seekCfgKeys) / sizeof(seekCfgKeys[0])),
    seekCfgSaved, &seekCfgSavedValid, reapply_seek_cfg,
};
static const FM_CfgGuardRange dv720SchedGuard = {
    0, DV720_SCHED_BASE, DV720_SCHED_BYTES,
    dv720SchedSaved, &dv720SchedSavedValid, reapply_dv720_burst_cfg,
};
static const FM_CfgGuardRange predictCfgGuard = {
    predictCfgKeys, 0u, (u32)(sizeof(predictCfgKeys) / sizeof(predictCfgKeys[0])),
    predictCfgSaved, &predictCfgSavedValid, reapply_predict_cfg,
};
static const FM_CfgGuardRange minBoxCfgGuard = {
    minBoxCfgKeys, 0u, (u32)(sizeof(minBoxCfgKeys) / sizeof(minBoxCfgKeys[0])),
    minBoxCfgSaved, &minBoxCfgSavedValid, reapply_min_box_cfg,
};
static const FM_CfgGuardRange preshotCfgGuard = {
    0, PRESHOT_CFG_BASE, PRESHOT_CFG_COUNT,
    preshotSaved, &preshotSavedValid, reapply_preshot_cfg,
};

/* An override is written only once the config flash save guard protects its keys; without
 * the guard a stock config save would store the override as the camera's own configuration. */
static inline u32 override_allowed(const FM_CfgGuardRange *guard, u32 requested)
{
    return (requested != 0u && FM_CfgGuard_protect(guard)) ? requested : 0u;
}

static void apply_cfg_list(const FM_CfgGuardRange *guard, const u8 *on_vals, u8 *saved,
                           u8 *saved_valid, u32 enabled)
{
    const u32 *keys = guard->keys;
    const u32 count = guard->count;
    volatile u8 *base = cfgdata_base();
    if (base == 0)
        return;
    enabled = override_allowed(guard, enabled);
    if (!*saved_valid) {
        for (u32 i = 0u; i < count; ++i) {
            if (keys[i] < XH2_CFGDATA_SIZE)
                saved[i] = base[keys[i]];
        }
        *saved_valid = 1u;
    }
    for (u32 i = 0u; i < count; ++i) {
        if (keys[i] < XH2_CFGDATA_SIZE) {
            base[keys[i]] = enabled ? on_vals[i] : saved[i];
            FM_bifAction.cfg_writes++;
        }
    }
}

static void apply_dv720_burst_cfg(u32 enabled)
{
    volatile u8 *base = cfgdata_base();
    if (base == 0)
        return;
    enabled = override_allowed(&dv720SchedGuard, enabled);
    if (!dv720SchedSavedValid) {
        for (u32 i = 0u; i < DV720_SCHED_BYTES; ++i)
            dv720SchedSaved[i] = base[DV720_SCHED_BASE + i];
        dv720SchedSavedValid = 1u;
    }
    if (!enabled) {
        for (u32 i = 0u; i < DV720_SCHED_BYTES; ++i)
            base[DV720_SCHED_BASE + i] = dv720SchedSaved[i];
        FM_bifAction.cfg_writes += DV720_SCHED_BYTES;
        return;
    }
    for (u32 m = 0u; m < DV720_SCHED_MODES; ++m) {
        u32 off = DV720_SCHED_BASE + m * DV720_SCHED_STRIDE;
        /* Keep period valid (1..32) and set 100% Slot-0 / 0% Slot-1 / 0% Slot-2. */
        if (base[off] == 0u)
            base[off] = 32u;
        for (u32 b = 0u; b < 4u; ++b) {
            base[off + 1u + b] = 0xffu; /* Slot-0: every tick */
            base[off + 5u + b] = 0x00u; /* Slot-1: never preempt Slot-0 */
            base[off + 9u + b] = 0x00u; /* Slot-2: never preempt Slot-0 */
        }
        FM_bifAction.cfg_writes += 12u;
    }
}

static void apply_preshot_cfg(u32 mode)
{
    volatile u8 *base = cfgdata_base();
    if (base == 0)
        return;
    mode = override_allowed(&preshotCfgGuard, mode); /* PRESHOT_STOCK is 0 */
    if (!preshotSavedValid) {
        for (u32 i = 0u; i < PRESHOT_CFG_COUNT; ++i)
            preshotSaved[i] = base[PRESHOT_CFG_BASE + i];
        preshotSavedValid = 1u;
    }
    const u8 *src = (mode == PRESHOT_2S) ? preshotVals2s
                  : (mode == PRESHOT_3S) ? preshotVals3s
                                         : preshotSaved;
    for (u32 i = 0u; i < PRESHOT_CFG_COUNT; ++i) {
        base[PRESHOT_CFG_BASE + i] = src[i];
        FM_bifAction.cfg_writes++;
    }
}

static void apply_min_box_cfg(u32 enabled)
{
    static const u8 min_box_on[2] = {1u, 1u};
    apply_cfg_list(&minBoxCfgGuard, min_box_on, minBoxCfgSaved, &minBoxCfgSavedValid, enabled);
}

static void apply_seek_cfg(u32 enabled)
{
    apply_cfg_list(&seekCfgGuard, seekCfgOnVals, seekCfgSaved, &seekCfgSavedValid, enabled);
}

static void apply_predict_cfg(u32 enabled)
{
    apply_cfg_list(&predictCfgGuard, predictCfgOnVals, predictCfgSaved, &predictCfgSavedValid,
                   enabled);
}

static void reapply_seek_cfg(void)
{
    apply_seek_cfg(__atomic_load_n(&FM_bifAction.focus_search_on, __ATOMIC_ACQUIRE));
}

static void reapply_dv720_burst_cfg(void)
{
    apply_dv720_burst_cfg(__atomic_load_n(&FM_bifAction.dv720_burst_on, __ATOMIC_ACQUIRE));
}

static void reapply_predict_cfg(void)
{
    apply_predict_cfg(__atomic_load_n(&FM_bifAction.bif_predict_on, __ATOMIC_ACQUIRE));
}

static void reapply_min_box_cfg(void)
{
    u32 mode = __atomic_load_n(&FM_bifAction.tele_crop_mode, __ATOMIC_ACQUIRE);
    apply_min_box_cfg(mode != TELE_CROP_OFF ? 1u : 0u);
}

static void reapply_preshot_cfg(void)
{
    apply_preshot_cfg(__atomic_load_n(&FM_bifAction.preshot_mode, __ATOMIC_ACQUIRE));
}

/* ---- Hook 1: Universal Software Focus Limiter (0x015489f8) -------------- */

struct xh2_limit_profile {
    u32 enable;
    u16 near_mm;
    u16 far_mm;
};

#define LIMITER_MIN_SPAN 4 /* encoder counts a limited range always keeps */

/* Site 0x015489f8 (bl 0x01548808 in af_drive_limits_compute):
 *   lo_out (*x5) = FAR/INF bound (smaller s16)
 *   hi_out (*x6) = NEAR/MFD bound (larger s16)
 * Preserves exact stock call when FOCUS LIMITER == OFF. */
void FM_BifAction_driveLimitsFinish(const void *profile, u32 row, u32 state,
                                    u32 temp, u32 kind, s16 *lo_out, s16 *hi_out)
{
    typedef void (*finish_fn)(const void *, u32, u32, u32, u32, s16 *, s16 *);
    typedef u32 (*cal_fn)(void);

    ((finish_fn)XH2_FN_DRIVE_LIMITS_FIN)(profile, row, state, temp, kind, lo_out, hi_out);

    u32 mode = __atomic_load_n(&FM_bifAction.limiter_mode, __ATOMIC_ACQUIRE);
    if (mode == LIMITER_OFF || lo_out == 0 || hi_out == 0)
        return;

    s32 lo = (s32)*lo_out; /* FAR/INF (smaller) */
    s32 hi = (s32)*hi_out; /* NEAR/MFD (larger) */
    if (lo >= hi)
        return;

    if (mode == LIMITER_5M_INF || mode == LIMITER_10M_INF) {
        u16 near_mm = (mode == LIMITER_5M_INF) ? 5000u : 10000u;
        if (((cal_fn)XH2_FN_LENS_CAL_ENABLED)() != 0u) {
            /* Calibrated lens: reuse stock distance-code converter cleanly. */
            struct xh2_limit_profile synth = {1u, near_mm, 65535u};
            s16 pre_hi = *hi_out;
            ((finish_fn)XH2_FN_DRIVE_LIMITS_FIN)(&synth, row, state, temp, kind, lo_out, hi_out);
            if (*hi_out < pre_hi)
                FM_bifAction.limiter_clamped++;
            return;
        }
        /* Uncalibrated / third-party lens fallback: keep far 50% (5m) or far 30% (10m) of span. */
        s32 span = hi - lo;
        s32 keep = (mode == LIMITER_5M_INF) ? (span / 2) : ((span * 3) / 10);
        if (keep < LIMITER_MIN_SPAN)
            keep = LIMITER_MIN_SPAN;
        s32 new_hi = lo + keep;
        if (new_hi < hi) {
            *hi_out = (s16)new_hi;
            FM_bifAction.limiter_clamped++;
        }
        return;
    }

    /* A stored position outside this lens's travel was taken with another lens or zoom
     * position. Clamping to it would close the range to one end, so stock's range stays. */
    s32 ref = __atomic_load_n(&FM_bifAction.limiter_ref_pos, __ATOMIC_ACQUIRE);
    if (ref < lo || ref > hi) {
        FM_bifAction.limiter_ref_outside++;
        return;
    }
    if (mode == LIMITER_HERE_INF) {
        /* Clamp NEAR bound to ref so lens focuses only in [INF(lo) .. ref]. */
        s32 new_hi = ref < lo + LIMITER_MIN_SPAN ? lo + LIMITER_MIN_SPAN : ref;
        if (new_hi < hi) {
            *hi_out = (s16)new_hi;
            FM_bifAction.limiter_clamped++;
        }
    } else if (mode == LIMITER_NEAR_HERE) {
        /* Clamp FAR bound to ref so lens focuses only in [ref .. MFD(hi)]. */
        s32 new_lo = ref > hi - LIMITER_MIN_SPAN ? hi - LIMITER_MIN_SPAN : ref;
        if (new_lo > lo) {
            *lo_out = (s16)new_lo;
            FM_bifAction.limiter_clamped++;
        }
    }
}

/* ---- Hook 2: DV720 2x Dynamic Pan-Zoom Tele-Crop (0x0316df2c) ----------- */

/* Site 0x0316df2c (bl 0x0316b530 in af_subject_frame_post):
 * msg_ptr + 0x58..0x64 holds {crop_x, crop_y, crop_h, crop_w} in 640x480 space.
 * Mutating it here atomically updates BOTH hardware movrsz (0x0316d810) AND
 * af_nms_and_select (0x031745d0) so output boxes auto-remap to full-frame coords! */
void FM_BifAction_subjFramePost(u32 msg_id, void *msg_ptr, u32 msg_len)
{
    typedef void (*post_fn)(u32, void *, u32);
    typedef int (*tick_fn)(u32 *);

    u32 mode = __atomic_load_n(&FM_bifAction.tele_crop_mode, __ATOMIC_ACQUIRE);
    if (mode != TELE_CROP_OFF && msg_id == 0x19e1u && msg_ptr != 0 && msg_len >= 0x68u) {
        volatile u32 *rect = (volatile u32 *)((volatile u8 *)msg_ptr + 0x58u);
        u32 ox = rect[0];
        u32 oy = rect[1];
        u32 oh = rect[2];
        u32 ow = rect[3];

        /* Only crop wide/full frames (never shrink an already-tiny Single/Zone box). */
        if (ow >= 480u && oh >= 320u && ox + ow <= 640u && oy + oh <= 480u) {
            __atomic_store_n(&teleFullX, ox, __ATOMIC_RELAXED);
            __atomic_store_n(&teleFullY, oy, __ATOMIC_RELAXED);
            __atomic_store_n(&teleFullW, ow, __ATOMIC_RELAXED);
            __atomic_store_n(&teleFullH, oh, __ATOMIC_RELEASE);

            int has_track = 0;
            u32 cx = ox + (ow >> 1);
            u32 cy = oy + (oh >> 1);

            FM_SubjectBoxSnapshot snap;
            FM_FocusTune_readSubjectBoxes(&snap);
            if (snap.count > 0u) {
                u32 now_tick = 0u;
                ((tick_fn)XH2_FN_KERNEL_GET_TICK)(&now_tick);
                if ((u32)(now_tick - snap.ticks) <= TELE_TRACK_STALE_TICKS) {
                    u32 best = 0u;
                    for (u32 i = 0u; i < snap.count && i < FM_SUBJECT_BOX_MAX; ++i) {
                        if (snap.boxes[i].active) {
                            best = i;
                            break;
                        }
                    }
                    u32 nx10k = ((u32)snap.boxes[best].x1 + (u32)snap.boxes[best].x2) >> 1;
                    u32 ny10k = ((u32)snap.boxes[best].y1 + (u32)snap.boxes[best].y2) >> 1;
                    cx = ox + (nx10k * ow + 5000u) / 10000u;
                    cy = oy + (ny10k * oh + 5000u) / 10000u;
                    has_track = 1;
                }
            }

            /* In 2X TRACK mode without a live target, interleave 1 full-frame scan every 4th
             * frame (45 Hz 2x zoom + 15 Hz full-frame wide scan at 60 Hz NPU cadence). */
            int do_crop = 1;
            if (mode == TELE_CROP_2X_TRACK && !has_track) {
                teleSearchCounter++;
                if ((teleSearchCounter & 3u) == 0u)
                    do_crop = 0;
            }

            if (do_crop) {
                u32 nw = (ow >> 1) & ~15u; /* 16-px / 32-byte aligned YUV422 width */
                u32 nh = (oh >> 1) & ~3u;
                if (nw >= 160u && nh >= 120u) {
                    u32 nx = (cx > (nw >> 1)) ? (cx - (nw >> 1)) : 0u;
                    u32 ny = (cy > (nh >> 1)) ? (cy - (nh >> 1)) : 0u;
                    if (nx < ox)
                        nx = ox;
                    if (ny < oy)
                        ny = oy;
                    if (nx + nw > ox + ow)
                        nx = ox + ow - nw;
                    if (ny + nh > oy + oh)
                        ny = oy + oh - nh;
                    /* Align nx to 8 px (16 bytes YUV422) for fast aligned movrsz DMA path. */
                    nx = (nx + 4u) & ~7u;
                    if (nx + nw > ox + ow)
                        nx = (ox + ow - nw) & ~7u;
                    ny &= ~1u;

                    rect[0] = nx;
                    rect[1] = ny;
                    rect[2] = nh;
                    rect[3] = nw;
                    FM_bifAction.tele_crop_applied++;
                }
            }
        }
    }

    ((post_fn)XH2_FN_SUBJ_POST_MSG)(msg_id, msg_ptr, msg_len);
}

/* ---- Hooks 3 & 4: AF-C FOCUS SEARCH area gate & search target ----------- */

/* True when at least one active AF area in `rec` (excluding whole-area slot 0x75) holds a
 * measured reading (area[i].type < 2 for source_kind < 7; byte +0x110 != 0 for >= 7).
 * Covers Single Point (area_count = 1), Zone (9), face/subject grids (3/6/12/15), and
 * Eye-AF (subject_kind == 3 adds extra eye slots 0x31..0x34). */
static int bif_record_has_area_reading(const volatile u8 *rec)
{
    if (rec == 0)
        return 0;
    u32 source_kind = rec[0x04u];
    u32 area_count = rec[0x0au];
    if (area_count > 0x75u)
        area_count = 0x75u;
    if (source_kind < 7u) {
        for (u32 i = 0u; i < area_count; ++i) {
            if (rec[0x0f4u + i * 0x14u] < 2u)
                return 1;
        }
        if (rec[0x0du] == 3u) {
            for (u32 i = 0x31u; i <= 0x34u; ++i) {
                if (rec[0x0f4u + i * 0x14u] < 2u)
                    return 1;
            }
        }
        return 0;
    }
    for (u32 i = 0u; i < area_count; ++i) {
        if (rec[0x110u + i * 0x14u] != 0u)
            return 1;
    }
    if (rec[0x0du] == 3u) {
        for (u32 i = 0x31u; i <= 0x34u; ++i) {
            if (rec[0x110u + i * 0x14u] != 0u)
                return 1;
        }
    }
    return 0;
}

/* Hook 3 (SITE_SEARCH_WANTED, bl lens_code_correct in af_phase_results_apply):
 * In an AF-C search with FOCUS SEARCH enabled, ignore stray non-area readings (keep sweeping
 * by marking header kind = 2), and when an AF area does have a reading, feed the search frame
 * target (header +4) into af_phase_results_apply's delta checks rather than the stale record. */
s32 FM_BifAction_searchWanted(u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6)
{
    typedef s32 (*correct_fn)(u32, u32, u32, u32, u32, u32, u32);
    typedef const volatile u8 *(*current_fn)(void);

    if (__atomic_load_n(&FM_bifAction.focus_search_on, __ATOMIC_ACQUIRE) != 0u &&
        *(const volatile u32 *)XH2_AF_PHASE_WORD_ADDR == 1u &&
        *(const volatile u32 *)XH2_AF_MODE_WORD_ADDR == 6u) {
        volatile u32 *kind = (volatile u32 *)XH2_AF_PHASE_HEAD_ADDR;
        if (*kind < 2u) {
            const volatile u8 *rec = ((current_fn)XH2_FN_AF_RESULT_CURRENT)();
            if (!bif_record_has_area_reading(rec)) {
                *kind = 2u;
                FM_bifAction.search_stray_ignored++;
            } else {
                return (s32)*(const volatile s16 *)(XH2_AF_PHASE_HEAD_ADDR + 4ul);
            }
        }
    }
    return ((correct_fn)XH2_FN_LENS_CODE_CORRECT)(a0, a1, a2, a3, a4, a5, a6);
}

/* Hook 4 (SITE_SEARCH_SET_TARGET, bl af_ctl_set_lens_target in PHASE_SEEK branch):
 * When an AF-C search ends with a reading (phase == 0 && mode == 6), invoke
 * af_ctl_set_lens_target() with mode 0 so it drives to the search frame target (header +4)
 * like a new press, then immediately restore mode 6. */
void FM_BifAction_searchSetTarget(void)
{
    typedef void (*set_target_fn)(void);

    if (__atomic_load_n(&FM_bifAction.focus_search_on, __ATOMIC_ACQUIRE) != 0u &&
        *(const volatile u32 *)XH2_AF_PHASE_WORD_ADDR == 0u &&
        *(const volatile u32 *)XH2_AF_MODE_WORD_ADDR == 6u) {
        volatile u32 *mode = (volatile u32 *)XH2_AF_MODE_WORD_ADDR;
        *mode = 0u;
        ((set_target_fn)XH2_FN_SET_LENS_TARGET)();
        *mode = 6u;
        FM_bifAction.search_target_applied++;
        return;
    }
    ((set_target_fn)XH2_FN_SET_LENS_TARGET)();
}

/* ---- Instant Recall Custom Hold (Birding & Portrait) -------------------- */

static void resync_stock_settings(void)
{
    typedef void (*resync_fn)(u32);
    ((resync_fn)XH2_FN_SETTINGS_RESYNC)(0u);
    FM_bifAction.recall_resyncs++;
}

/* Raw value a held recall substitutes for a stock setting read through 0x011335ec. */
int FM_BifAction_settingOverride(u32 setting, int *value)
{
    u32 slot = __atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE);
    if (slot == 0u)
        return 0;
    switch (setting & ~1u) { /* still setting and its movie twin */
    case XH2_SETP_FACEDETECT:
        *value = (slot == 1u) ? 0 : 1;
        return 1;
    case XH2_SETP_DETECT_STATUS:
        *value = (slot == 1u) ? 0 : 1;
        return 1;
    case XH2_SETP_DETECT_TYPE:
        if (slot != 1u)
            return 0;
        *value = XH2_DETECT_TYPE_BIRD;
        return 1;
    default:
        return 0;
    }
}

static void recall_engage(u32 masked_key, u32 slot)
{
    recallSavedFlags   = FM_FocusTune_rawFlags();
    recallSavedRectDeadband = FM_FocusTune_rawRectDeadband();
    recallSavedSeek    = FM_bifAction.focus_search_on;
    recallSavedBurst   = FM_bifAction.dv720_burst_on;
    recallSavedPredict = FM_bifAction.bif_predict_on;
    recallSavedTele    = FM_bifAction.tele_crop_mode;

    if (slot == 1u) {
        /* Instant BIF Action Turbo: ACTION S4 + PAF120 + MOTOR_FULL + HL PROTECT + SMOOTH OFF. */
        FM_FocusTune_applyPreset(0u, 3u); /* ACTION S4 */
        FM_FocusTune_applyOption(FM_FOCUS_OPT_PAF120, 1u);
        FM_FocusTune_applyOption(FM_FOCUS_OPT_MOTOR_FULL, 1u);
        FM_FocusTune_applySmooth(0u, 0u);    /* OFF: instant snap */
        FM_FocusTune_applySubjectAe(0u, 2u); /* HL PROTECT for bright plumage */

        FM_BifAction_applyFocusSearch(0u, 1u);
        FM_BifAction_applyDv720Burst(0u, 1u);
        FM_BifAction_applyBifPredict(0u, 1u);
        if (FM_bifAction.tele_crop_mode == TELE_CROP_OFF)
            FM_BifAction_applyTeleCrop(0u, TELE_CROP_2X_TRACK);
    } else {
        /* Instant Portrait / Eye-AF Hold: PORTRAIT S5 + EYE-AF 3X3 + HONEST BOX + GENTLE + STICKY. */
        FM_FocusTune_applyPreset(0u, 5u); /* PORTRAIT S5 */
        FM_FocusTune_applyOption(FM_FOCUS_OPT_EYE_GRID3X3, 1u);
        FM_FocusTune_applyOption(FM_FOCUS_OPT_HONEST_BOX, 1u);
        FM_FocusTune_applySmooth(0u, 1u);    /* GENTLE */
        FM_FocusTune_applyLock(0u, 1u);      /* STICKY */
        FM_FocusTune_applySubjectAe(0u, 1u); /* SUBJECT AE */

        FM_BifAction_applyFocusSearch(0u, 0u);
        FM_BifAction_applyBifPredict(0u, 0u);
        FM_BifAction_applyTeleCrop(0u, TELE_CROP_OFF);
    }

    /* The override is live once recall_active is set: bird detection for slot 1, face
     * detection with subject detection off for slot 2. */
    recallActiveKey = masked_key;
    __atomic_store_n(&FM_bifAction.recall_active, slot, __ATOMIC_RELEASE);
    FM_bifAction.recall_triggers++;
    resync_stock_settings();
}

static void recall_release(void)
{
    if (!__atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE))
        return;

    __atomic_store_n(&FM_bifAction.recall_active, 0u, __ATOMIC_RELEASE);
    recallActiveKey = 0u;
    recallConsumedKey = 0u;

    FM_FocusTune_setRawFlags(recallSavedFlags);
    FM_FocusTune_setRawRectDeadband(recallSavedRectDeadband);
    FM_BifAction_applyFocusSearch(0u, recallSavedSeek);
    FM_BifAction_applyDv720Burst(0u, recallSavedBurst);
    FM_BifAction_applyBifPredict(0u, recallSavedPredict);
    FM_BifAction_applyTeleCrop(0u, recallSavedTele);

    /* recall_active is already 0, so stock reads the stored settings again. */
    resync_stock_settings();
}

static int recall_mode_matches_key(u32 rmode, u32 masked, int *consume_out)
{
    if (rmode == RECALL_AEL_HOLD && masked == XH2_KEY_AEL) {
        *consume_out = 1;
        return 1;
    }
    if (rmode == RECALL_AFON_HOLD && masked == XH2_KEY_AFON) {
        *consume_out = 0; /* Pass-through so AF-ON still triggers autofocus! */
        return 1;
    }
    if (rmode == RECALL_STICK_HOLD && masked == XH2_KEY_STICK_PUSH) {
        *consume_out = 1;
        return 1;
    }
    return 0;
}

int FM_BifAction_event(u32 id, u32 param, u32 ticks)
{
    (void)param;
    (void)ticks;
    u32 masked = id & 0xfffff3ffu;
    u32 phase = (masked < 0x6000u) ? (id & 0xc00u) : 0u; /* 0=press, 0x400=repeat, 0x800=release */

    if (__atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE)) {
        if (masked == recallActiveKey) {
            int consumed = (recallConsumedKey == masked);
            if (phase == 0x800u) {
                recall_release();
                return consumed ? 1 : 0;
            }
            return consumed ? 1 : 0;
        }
        return 0;
    }

    if (phase != 0u)
        return 0;

    u32 slot = 0u;
    int consume = 1;
    u32 bird_mode = __atomic_load_n(&FM_bifAction.recall_mode, __ATOMIC_ACQUIRE);
    u32 port_mode = __atomic_load_n(&FM_bifAction.portrait_recall_mode, __ATOMIC_ACQUIRE);
    if (bird_mode != RECALL_OFF && recall_mode_matches_key(bird_mode, masked, &consume))
        slot = 1u;
    else if (port_mode != RECALL_OFF && recall_mode_matches_key(port_mode, masked, &consume))
        slot = 2u;
    else
        return 0;

    /* Live-View guard: never engage inside Menu or Playback. */
    if (*(const volatile u32 *)XH2_UI_MODE_ADDR != XH2_UI_MODE_REC)
        return 0;
    if (*(const volatile u32 *)XH2_MENU_ACTIVE_ADDR != 0u)
        return 0;

    recallConsumedKey = consume ? masked : 0u;
    recall_engage(masked, slot);
    return consume ? 1 : 0;
}

void FM_BifAction_idle(u32 ticks)
{
    (void)ticks;
    if (__atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE)) {
        if (*(const volatile u32 *)XH2_UI_MODE_ADDR != XH2_UI_MODE_REC ||
            *(const volatile u32 *)XH2_MENU_ACTIVE_ADDR != 0u) {
            recall_release();
        }
    }
}

/* ---- Public menu getters / setters (wait-free) -------------------------- */

int FM_BifAction_currentLimiter(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.limiter_mode, __ATOMIC_RELAXED);
}

int FM_BifAction_applyLimiter(u32 context, u32 mode)
{
    (void)context;
    if (mode >= LIMITER_MODE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_bifAction.limiter_mode, __ATOMIC_RELAXED);
    if (mode == LIMITER_HERE_INF || mode == LIMITER_NEAR_HERE) {
        s16 pos = *(const volatile s16 *)XH2_LENS_POS_ADDR;
        __atomic_store_n(&FM_bifAction.limiter_ref_pos, (s32)pos, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&FM_bifAction.limiter_mode, mode, __ATOMIC_RELEASE);
    return prev != mode || mode == LIMITER_HERE_INF || mode == LIMITER_NEAR_HERE;
}

s32 FM_BifAction_limiterRefPos(void)
{
    return __atomic_load_n(&FM_bifAction.limiter_ref_pos, __ATOMIC_ACQUIRE);
}

void FM_BifAction_restoreLimiter(u32 mode, s32 ref_pos)
{
    if (mode >= LIMITER_MODE_COUNT)
        return;
    __atomic_store_n(&FM_bifAction.limiter_ref_pos, ref_pos, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_bifAction.limiter_mode, mode, __ATOMIC_RELEASE);
}

int FM_BifAction_currentFocusSearch(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.focus_search_on, __ATOMIC_RELAXED);
}

int FM_BifAction_applyFocusSearch(u32 context, u32 enabled)
{
    (void)context;
    u32 next = enabled ? 1u : 0u;
    u32 prev = __atomic_load_n(&FM_bifAction.focus_search_on, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_bifAction.focus_search_on, next, __ATOMIC_RELEASE);
    apply_seek_cfg(next);
    return prev != next;
}

int FM_BifAction_currentDv720Burst(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.dv720_burst_on, __ATOMIC_RELAXED);
}

int FM_BifAction_applyDv720Burst(u32 context, u32 enabled)
{
    (void)context;
    u32 next = enabled ? 1u : 0u;
    u32 prev = __atomic_load_n(&FM_bifAction.dv720_burst_on, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_bifAction.dv720_burst_on, next, __ATOMIC_RELEASE);
    apply_dv720_burst_cfg(next);
    return prev != next;
}

int FM_BifAction_currentBifPredict(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.bif_predict_on, __ATOMIC_RELAXED);
}

int FM_BifAction_applyBifPredict(u32 context, u32 enabled)
{
    (void)context;
    u32 next = enabled ? 1u : 0u;
    u32 prev = __atomic_load_n(&FM_bifAction.bif_predict_on, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_bifAction.bif_predict_on, next, __ATOMIC_RELEASE);
    apply_predict_cfg(next);
    return prev != next;
}

int FM_BifAction_predictEnabled(void)
{
    return __atomic_load_n(&FM_bifAction.bif_predict_on, __ATOMIC_ACQUIRE) != 0u ? 1 : 0;
}

int FM_BifAction_currentTeleCrop(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.tele_crop_mode, __ATOMIC_RELAXED);
}

int FM_BifAction_applyTeleCrop(u32 context, u32 mode)
{
    (void)context;
    if (mode >= TELE_CROP_MODE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_bifAction.tele_crop_mode, __ATOMIC_RELAXED);
    teleSearchCounter = 0u;
    __atomic_store_n(&FM_bifAction.tele_crop_mode, mode, __ATOMIC_RELEASE);
    apply_min_box_cfg(mode != TELE_CROP_OFF ? 1u : 0u);
    return prev != mode;
}

u32 FM_BifAction_teleCropMode(void)
{
    return __atomic_load_n(&FM_bifAction.tele_crop_mode, __ATOMIC_ACQUIRE);
}

int FM_BifAction_fullCanvas(u32 *ox, u32 *oy, u32 *ow, u32 *oh)
{
    if (__atomic_load_n(&FM_bifAction.tele_crop_mode, __ATOMIC_ACQUIRE) == TELE_CROP_OFF)
        return 0;
    u32 fh = __atomic_load_n(&teleFullH, __ATOMIC_ACQUIRE);
    u32 fw = __atomic_load_n(&teleFullW, __ATOMIC_RELAXED);
    if (fw < 480u || fh < 320u)
        return 0;
    *ox = __atomic_load_n(&teleFullX, __ATOMIC_RELAXED);
    *oy = __atomic_load_n(&teleFullY, __ATOMIC_RELAXED);
    *ow = fw;
    *oh = fh;
    return 1;
}

int FM_BifAction_currentPreShotRoll(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.preshot_mode, __ATOMIC_RELAXED);
}

int FM_BifAction_applyPreShotRoll(u32 context, u32 mode)
{
    (void)context;
    if (mode >= PRESHOT_MODE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_bifAction.preshot_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_bifAction.preshot_mode, mode, __ATOMIC_RELEASE);
    apply_preshot_cfg(mode);
    return prev != mode;
}

int FM_BifAction_currentBirdRecall(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.recall_mode, __ATOMIC_RELAXED);
}

int FM_BifAction_applyBirdRecall(u32 context, u32 mode)
{
    (void)context;
    if (mode >= RECALL_MODE_COUNT)
        return 0;
    if (__atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE) == 1u)
        recall_release();
    u32 prev = __atomic_load_n(&FM_bifAction.recall_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_bifAction.recall_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

int FM_BifAction_currentPortraitRecall(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_bifAction.portrait_recall_mode, __ATOMIC_RELAXED);
}

int FM_BifAction_applyPortraitRecall(u32 context, u32 mode)
{
    (void)context;
    if (mode >= RECALL_MODE_COUNT)
        return 0;
    if (__atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE) == 2u)
        recall_release();
    u32 prev = __atomic_load_n(&FM_bifAction.portrait_recall_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_bifAction.portrait_recall_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

int FM_BifAction_recallActive(void)
{
    return __atomic_load_n(&FM_bifAction.recall_active, __ATOMIC_ACQUIRE) != 0u ? 1 : 0;
}

/* ---- Trampoline + Hook Installer ---------------------------------------- */

static int trampoline_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == BIF_TRAMP_LDR_X16 && slot[1] == BIF_TRAMP_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

static inline u64 bif_tramp_addr(u32 index)
{
    return index < BIF_TRAMP_EXT_INDEX
        ? (BIF_TRAMP_BASE + BIF_TRAMP_SIZE * (u64)index)
        : (BIF_TRAMP_EXT_BASE + BIF_TRAMP_SIZE * (u64)(index - BIF_TRAMP_EXT_INDEX));
}

static int install_bif_hook(u32 index, u64 site, u32 old_word, u32 link, u64 veneer)
{
    FM_FocusPatchResult *tr = &FM_bifAction.trampoline[index];
    FM_FocusPatchResult *hr = &FM_bifAction.hook[index];
    const u64 slot_addr = bif_tramp_addr(index);
    volatile u32 *slot = (volatile u32 *)slot_addr;
    const u64 page = slot_addr & ~4095ul;

    tr->word = 0u;
    tr->par = FM_FocusPatch_translate(page);
    if ((tr->par & 1ul) || (tr->par & 0x0000fffffffff000ul) != page) {
        tr->result = BIF_TRAMP_NOT_WRITABLE;
        return 0;
    }
    if (trampoline_matches(slot, veneer)) {
        tr->word = slot[0];
        tr->result = BIF_TRAMP_ALREADY_WRITTEN;
    } else {
        for (int i = 0; i < 4; ++i) {
            if (slot[i] != 0u) {
                tr->word = slot[i];
                tr->result = BIF_TRAMP_SLOT_NOT_ZERO;
                return 0;
            }
        }
        slot[0] = BIF_TRAMP_LDR_X16;
        slot[1] = BIF_TRAMP_BR_X16;
        slot[2] = (u32)veneer;
        slot[3] = (u32)(veneer >> 32);
        FM_FocusPatch_syncCode(slot_addr, BIF_TRAMP_SIZE);
        tr->word = slot[0];
        tr->result = trampoline_matches(slot, veneer) ? BIF_TRAMP_WRITTEN : BIF_TRAMP_WRITE_FAILED;
        if (tr->result != BIF_TRAMP_WRITTEN)
            return 0;
    }

    const FM_FocusPatchHook hook = {site, slot_addr, old_word, link};
    FM_FocusPatch_apply(&hook, hr);
    return hr->result == FM_FOCUS_PATCH_WRITTEN || hr->result == FM_FOCUS_PATCH_ALREADY_WRITTEN;
}

void FM_BifAction_start(void)
{
    const struct {
        u64 site;
        u32 old;
        u32 link;
        u64 veneer;
    } specs[BIF_HOOK_COUNT] = {
        {SITE_DRIVE_LIMITS,      OLD_DRIVE_LIMITS,      1u, (u64)FM_BifAction_driveLimitsFinish},
        {SITE_SUBJ_FRAME_POST,   OLD_SUBJ_FRAME_POST,   1u, (u64)FM_BifAction_subjFramePost},
        {SITE_SEARCH_WANTED,     OLD_SEARCH_WANTED,     1u, (u64)FM_BifAction_searchWanted},
        {SITE_SEARCH_SET_TARGET, OLD_SEARCH_SET_TARGET, 1u, (u64)FM_BifAction_searchSetTarget},
    };
    u32 ok = 0u;
    for (u32 i = 0u; i < BIF_HOOK_COUNT; ++i) {
        if (install_bif_hook(i, specs[i].site, specs[i].old, specs[i].link, specs[i].veneer))
            ok++;
    }
    FM_bifAction.installed = (ok == BIF_HOOK_COUNT) ? 1u : 0u;
}
