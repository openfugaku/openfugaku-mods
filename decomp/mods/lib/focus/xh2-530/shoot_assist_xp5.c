/* X-H2 5.30 Shooting Assist: Auto-ISO Focal-Length Scaling & IBIS Auto-Off.
 *
 * 1. Auto-ISO Min Shutter Scaling (AUTO-ISO MIN = 0xd8b):
 *    - Hooks the single convergence call 0x03030950 (bl 0x01542da8) inside
 *      0x030308f4 (Auto-ISO AUTO min-shutter resolver, covering all 11 AE
 *      callers and both XF electronic lenses and manual mount-adapter lenses).
 *    - Scales the 100x effective focal length passed to stock 0x01542da8:
 *        0 = STOCK     (1/1f, stock 1/500 s upper clamp cfg[0x616c]=90)
 *        1 = 1/1F 4000 (1/1f, uncapped up to 1/4000 s via cfg[0x616c]=120)
 *        2 = 1/2F      (2x focal length -> +1.0 EV faster, up to 1/4000 s)
 *        3 = 1/3F      (3x focal length -> +1.58 EV faster, up to 1/4000 s)
 *        4 = 1/4F      (4x focal length -> +2.0 EV faster, up to 1/4000 s)
 *    - Trampoline occupies 0x03196de0..0x03196def (1 x 16 B, clear of
 *      bif_action 0x03196dc0..0x03196ddf).
 *
 * 2. IBIS Auto-Off Above Shutter Speed Threshold (IBIS AUTO-OFF = 0xd8c):
 *    - Runs on UI task 1 inside FM_ShootAssist_idle(ticks) (2-4 Hz).
 *    - Reads live AE shutter speed at 0x0229ae2c (s32, 1/N * 100 units; valid
 *      when (*(u16*)0x0229ae66 & 1) == 0 and wShutterSpeed 0x02680438 != -1).
 *    - Uses stock temporary IBIS override 0x01405058(disable_flag, NULL):
 *        disable_flag = 1 -> sends M4 mailbox cmd 0x80 mode 0 (OFF/Center)
 *        disable_flag = 0 -> restores saved user IS MODE (0x0261c9a8)
 *    - Applies 1 full stop of hysteresis so IBIS never chatters in borderline
 *      light, and restores IBIS on OFF, menu open, movie mode or Live-View exit.
 *    - Sends a command only while the shutter button is up, and at least
 *      300 ms after the last command or the button's release, so the stage is
 *      never switched during a half-press, an exposure or a burst.
 *    - Stock uses the same override (0x02f6f414: suspend from 0x031642b0,
 *      give back from 0x030d4e3c and 0x030d9c44). Its state byte 0x0207a4f0
 *      is set from the request by the completion handler 0x013f80f8. This
 *      setting never takes over a suspension stock made, and when stock gives
 *      IBIS back under a suspension made here, the next idle follows the byte.
 *
 * 100% RAM-only, -mgeneral-regs-only, wait-free menu getters/setters.
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef uint64_t u64;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint16_t u16;
typedef uint8_t  u8;

/* ---- Verified xh2-530 addresses & stock words --------------------------- */
#define SHOOT_TRAMP_BASE          0x03196de0ul
#define SHOOT_TRAMP_SIZE          16ul
#define SHOOT_TRAMP_LDR_X16       0x58000050u
#define SHOOT_TRAMP_BR_X16        0xd61f0200u

/* 0x030308f4 Auto-ISO AUTO log2(x/100) Tv100 conversion call site */
#define SITE_AUTO_ISO_LOG2        0x03030950ul
#define OLD_AUTO_ISO_LOG2         0x97944916u /* bl 0x01542da8 */
#define FN_AUTO_ISO_LOG2          0x01542da8ul

/* RAM cfgdata pointer (0x020c1458) & Auto-ISO max Tv100/10 byte (0x616c) */
#define XH2_CFGDATA_PTR_ADDR      0x020c1458ul
#define XH2_CFGDATA_SIZE          0x007e0000u
#define XH2_CFG_AUTO_ISO_MAX_TV   0x616cu /* s8: stock 90 (900 = 1/500s) -> 120 (1200 = 1/4000s) */
#define AUTO_ISO_UNCAP_CFG_VAL    120u

/* Live AE shutter speed & IBIS temporary override */
#define XH2_LIVE_AE_TV_ADDR       0x0229ae2cul /* s32: 1/N * 100 for sub-sec, <0 for >=1s */
#define XH2_LIVE_AE_VALID_ADDR    0x0229ae66ul /* u16: bit 0 == 1 means invalid */
#define XH2_INPUT_SHUTTER_ADDR    0x02680438ul /* s32: -1 == BULB */
#define XH2_IBIS_USER_MODE_ADDR   0x0261c9a8ul /* u8: saved wire IS mode (0=OFF, 1=CONT, 2=SHOOT) */
#define XH2_FN_IBIS_OVERRIDE      0x01405058ul /* u64 (u32 disable_flag, void *cb) */
#define XH2_IBIS_OVERRIDE_STATE   0x0207a4f0ul /* u8: 1 once the override holds IBIS off (0x013f810c) */
#define XH2_UI_SHOOTING_SEL       0x026802d4ul /* u32: 3 = movie (STILL/MOVIE selector) */
#define XH2_UI_SHOOTING_SEL_MOVIE 3u
/* Shutter half press; the camera sent this id. */
#define XH2_KEY_S1                0x0007u
#define IBIS_QUIET_TICKS          30u          /* 300 ms of 10 ms kernel ticks */

/* Live-View / Menu guards */
#define XH2_UI_MODE_ADDR          0x026b8860ul
#define XH2_UI_MODE_REC           3u
#define XH2_MENU_ACTIVE_ADDR      0x024303d8ul

enum {
    SHOOT_TRAMP_WRITTEN = 1,
    SHOOT_TRAMP_NOT_WRITABLE,
    SHOOT_TRAMP_SLOT_NOT_ZERO,
    SHOOT_TRAMP_ALREADY_WRITTEN,
    SHOOT_TRAMP_WRITE_FAILED,
};

enum {
    AUTO_ISO_STOCK = 0,
    AUTO_ISO_1F_4000,
    AUTO_ISO_2F,
    AUTO_ISO_3F,
    AUTO_ISO_4F,
    AUTO_ISO_MODE_COUNT,
};

enum {
    IBIS_AUTO_OFF_DISABLED = 0,
    IBIS_AUTO_OFF_1000,
    IBIS_AUTO_OFF_2000,
    IBIS_AUTO_OFF_4000,
    IBIS_AUTO_OFF_MODE_COUNT,
};

struct FM_ShootAssist {
    u32 installed;         /* +0x00 */
    u32 auto_iso_mode;     /* +0x04: 0..4 */
    u32 auto_iso_calls;    /* +0x08 */
    u32 ibis_mode;         /* +0x0c: 0..3 */
    u32 ibis_suppressed;   /* +0x10: 1 while a suspension made here is in force */
    u32 ibis_toggles;      /* +0x14 */
    s32 ibis_last_tv;      /* +0x18 */
    u32 cfg_writes;        /* +0x1c */
    u32 ibis_deferred;     /* +0x20: idles that wanted a command while the shutter or quiet time held it back */
    u32 ibis_resynced;     /* +0x24: suppressions stock ended, found through 0x0207a4f0 */
    u32 shutter_held;      /* +0x28: 1 between the S1 press and release events */
    u32 quiet_from;        /* +0x2c: kernel tick of the last command or S1 release */
    FM_FocusPatchResult hook;
    FM_FocusPatchResult trampoline;
};

struct FM_ShootAssist FM_shootAssist;

static u8 autoIsoMaxSaved;
static u8 autoIsoMaxSavedValid;

static inline volatile u8 *cfgdata_base(void)
{
    return *(volatile u8 *const volatile *)XH2_CFGDATA_PTR_ADDR;
}

static void reapply_auto_iso_max_cfg(void);

static const FM_CfgGuardRange autoIsoMaxGuard = {
    0, XH2_CFG_AUTO_ISO_MAX_TV, 1u, &autoIsoMaxSaved, &autoIsoMaxSavedValid,
    reapply_auto_iso_max_cfg,
};

static void apply_auto_iso_max_cfg(u32 mode)
{
    volatile u8 *base = cfgdata_base();
    if (base == 0)
        return;
    if (!autoIsoMaxSavedValid) {
        autoIsoMaxSaved = base[XH2_CFG_AUTO_ISO_MAX_TV];
        autoIsoMaxSavedValid = 1u;
    }
    /* The override is written only once the config flash save guard protects the key;
     * without the guard a stock config save would store 120 as the camera's own limit. */
    base[XH2_CFG_AUTO_ISO_MAX_TV] = (mode != AUTO_ISO_STOCK && FM_CfgGuard_protect(&autoIsoMaxGuard))
                                        ? (u8)AUTO_ISO_UNCAP_CFG_VAL
                                        : autoIsoMaxSaved;
    FM_shootAssist.cfg_writes++;
}

static void reapply_auto_iso_max_cfg(void)
{
    apply_auto_iso_max_cfg(__atomic_load_n(&FM_shootAssist.auto_iso_mode, __ATOMIC_ACQUIRE));
}

/* ---- Hook: Auto-ISO AUTO focal-length log2 -> Tv100 (0x03030950) -------- */

int FM_shootAutoIsoLog2(u32 eff_focal_100)
{
    typedef int (*log2_tv_fn)(u32);
    u32 mode = __atomic_load_n(&FM_shootAssist.auto_iso_mode, __ATOMIC_RELAXED);
    FM_shootAssist.auto_iso_calls++;

    u32 mult = 1u;
    if (mode == AUTO_ISO_2F)
        mult = 2u;
    else if (mode == AUTO_ISO_3F)
        mult = 3u;
    else if (mode == AUTO_ISO_4F)
        mult = 4u;

    if (eff_focal_100 != 0u && mult > 1u) {
        u64 scaled = (u64)eff_focal_100 * (u64)mult;
        if (scaled > 0x7fffffffu)
            scaled = 0x7fffffffu;
        eff_focal_100 = (u32)scaled;
    }
    return ((log2_tv_fn)FN_AUTO_ISO_LOG2)(eff_focal_100);
}

/* ---- IBIS Auto-Off Above Shutter Speed Threshold ------------------------ */

static int quiet_time_over(u32 ticks)
{
    return (u32)(ticks - FM_shootAssist.quiet_from) >= IBIS_QUIET_TICKS;
}

/* A command goes out only with the shutter button up and after the quiet time; a later
 * idle sends what this one could not. */
static int command_allowed(u32 ticks)
{
    if (FM_shootAssist.shutter_held || !quiet_time_over(ticks)) {
        FM_shootAssist.ibis_deferred++;
        return 0;
    }
    return 1;
}

static void send_ibis_override(u32 suppress, u32 ticks)
{
    typedef u64 (*ibis_override_fn)(u32, void *);
    (void)((ibis_override_fn)XH2_FN_IBIS_OVERRIDE)(suppress, 0);
    __atomic_store_n(&FM_shootAssist.ibis_suppressed, suppress, __ATOMIC_RELEASE);
    FM_shootAssist.quiet_from = ticks;
    FM_shootAssist.ibis_toggles++;
}

/* Hold IBIS off. A suspension stock made itself is left alone: it is not this
 * setting's to take over or to give back. */
static void suppress_ibis(u32 ticks)
{
    if (FM_shootAssist.ibis_suppressed ||
        *(const volatile u8 *)XH2_IBIS_OVERRIDE_STATE != 0u)
        return;
    if (command_allowed(ticks))
        send_ibis_override(1u, ticks);
}

/* Give back a suspension made here. */
static void restore_ibis(u32 ticks)
{
    if (FM_shootAssist.ibis_suppressed && command_allowed(ticks))
        send_ibis_override(0u, ticks);
}

/* S1 is down from its press event to its release event. A missed release keeps
 * commands back only until the next half press ends. */
void FM_ShootAssist_event(u32 id, u32 ticks)
{
    if ((id & 0xfffff3ffu) != XH2_KEY_S1)
        return;
    if ((id & 0xc00u) == 0x800u) { /* 0 = press, 0x400 = repeat, 0x800 = release */
        FM_shootAssist.shutter_held = 0u;
        FM_shootAssist.quiet_from = ticks;
    } else {
        FM_shootAssist.shutter_held = 1u;
    }
}

void FM_ShootAssist_idle(u32 ticks)
{
    u32 mode = __atomic_load_n(&FM_shootAssist.ibis_mode, __ATOMIC_ACQUIRE);

    /* Stock gave IBIS back under a suspension made here, or the stabilizer was not
     * running and took no command: the suspension is over. */
    if (FM_shootAssist.ibis_suppressed && quiet_time_over(ticks) &&
        *(const volatile u8 *)XH2_IBIS_OVERRIDE_STATE == 0u) {
        __atomic_store_n(&FM_shootAssist.ibis_suppressed, 0u, __ATOMIC_RELEASE);
        FM_shootAssist.quiet_from = ticks;
        FM_shootAssist.ibis_resynced++;
    }

    /* Outside REC Live View, inside Menu, in movie mode, or when disabled: restore IBIS. */
    if (mode == IBIS_AUTO_OFF_DISABLED ||
        *(const volatile u32 *)XH2_UI_MODE_ADDR != XH2_UI_MODE_REC ||
        *(const volatile u32 *)XH2_MENU_ACTIVE_ADDR != 0u ||
        *(const volatile u32 *)XH2_UI_SHOOTING_SEL == XH2_UI_SHOOTING_SEL_MOVIE) {
        restore_ibis(ticks);
        return;
    }

    /* Do not issue mailbox traffic when user already set stock IS MODE == OFF. */
    if (!FM_shootAssist.ibis_suppressed &&
        *(const volatile u8 *)XH2_IBIS_USER_MODE_ADDR == 0u) {
        return;
    }

    /* Validity & BULB guard before acting on live AE shutter speed. */
    if ((*(const volatile u16 *)XH2_LIVE_AE_VALID_ADDR & 1u) != 0u)
        return;
    if (*(const volatile s32 *)XH2_INPUT_SHUTTER_ADDR == -1) {
        restore_ibis(ticks);
        return;
    }

    s32 off_thresh = 200000; /* 1/2000 s */
    s32 on_thresh  = 100000; /* 1/1000 s (1-stop hysteresis) */
    if (mode == IBIS_AUTO_OFF_1000) {
        off_thresh = 100000;
        on_thresh  = 50000;
    } else if (mode == IBIS_AUTO_OFF_4000) {
        off_thresh = 400000;
        on_thresh  = 200000;
    }

    s32 live_tv = *(const volatile s32 *)XH2_LIVE_AE_TV_ADDR;
    FM_shootAssist.ibis_last_tv = live_tv;

    if (live_tv >= off_thresh)
        suppress_ibis(ticks);
    else if (live_tv <= on_thresh)
        restore_ibis(ticks);
}

/* ---- Public menu getters / setters (wait-free) -------------------------- */

int FM_ShootAssist_currentAutoIso(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_shootAssist.auto_iso_mode, __ATOMIC_RELAXED);
}

int FM_ShootAssist_applyAutoIso(u32 context, u32 mode)
{
    (void)context;
    if (mode >= AUTO_ISO_MODE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_shootAssist.auto_iso_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_shootAssist.auto_iso_mode, mode, __ATOMIC_RELEASE);
    apply_auto_iso_max_cfg(mode);
    return prev != mode;
}

int FM_ShootAssist_currentIbisAutoOff(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_shootAssist.ibis_mode, __ATOMIC_RELAXED);
}

int FM_ShootAssist_applyIbisAutoOff(u32 context, u32 mode)
{
    (void)context;
    if (mode >= IBIS_AUTO_OFF_MODE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_shootAssist.ibis_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_shootAssist.ibis_mode, mode, __ATOMIC_RELEASE);
    /* OFF gives IBIS back from the next idle, under the same shutter and quiet-time rules. */
    return prev != mode;
}

/* ---- Trampoline + Hook Installer ---------------------------------------- */

static int trampoline_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == SHOOT_TRAMP_LDR_X16 && slot[1] == SHOOT_TRAMP_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

void FM_ShootAssist_start(void)
{
    if (FM_shootAssist.installed)
        return;

    FM_FocusPatchResult *tr = &FM_shootAssist.trampoline;
    FM_FocusPatchResult *hr = &FM_shootAssist.hook;
    const u64 slot_addr = SHOOT_TRAMP_BASE;
    const u64 veneer = (u64)(uintptr_t)&FM_shootAutoIsoLog2;
    volatile u32 *slot = (volatile u32 *)slot_addr;
    const u64 page = slot_addr & ~4095ul;

    tr->word = 0u;
    tr->par = FM_FocusPatch_translate(page);
    if ((tr->par & 1ul) || (tr->par & 0x0000fffffffff000ul) != page) {
        tr->result = SHOOT_TRAMP_NOT_WRITABLE;
        return;
    }

    if (trampoline_matches(slot, veneer)) {
        tr->result = SHOOT_TRAMP_ALREADY_WRITTEN;
    } else {
        for (u32 w = 0u; w < 4u; ++w) {
            if (slot[w] != 0u) {
                tr->result = SHOOT_TRAMP_SLOT_NOT_ZERO;
                tr->word = slot[w];
                return;
            }
        }
        slot[0] = SHOOT_TRAMP_LDR_X16;
        slot[1] = SHOOT_TRAMP_BR_X16;
        slot[2] = (u32)veneer;
        slot[3] = (u32)(veneer >> 32);
        FM_FocusPatch_syncCode(slot_addr, SHOOT_TRAMP_SIZE);
        tr->result = trampoline_matches(slot, veneer) ? SHOOT_TRAMP_WRITTEN : SHOOT_TRAMP_WRITE_FAILED;
        if (tr->result != SHOOT_TRAMP_WRITTEN)
            return;
    }

    const FM_FocusPatchHook hook = {
        SITE_AUTO_ISO_LOG2,
        slot_addr,
        OLD_AUTO_ISO_LOG2,
        1u, /* bl */
    };
    FM_FocusPatch_apply(&hook, hr);
    if (hr->result == FM_FOCUS_PATCH_WRITTEN || hr->result == FM_FOCUS_PATCH_ALREADY_WRITTEN)
        FM_shootAssist.installed = 1u;
}
