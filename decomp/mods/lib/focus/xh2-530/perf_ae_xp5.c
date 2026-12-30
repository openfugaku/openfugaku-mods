/* X-H2 5.30 Performance & Subject-Aware AE Module:
 *
 *   1. All-Subject AE (SUBJECT AE = SUBJECT / HL PROTECT):
 *      Stock xh2-530 already integrates hardware Y/R/G/B metering for up to 9
 *      DV720 subject ROIs (0x7dc82c40..0x7dc82c7c), then blocks non-human
 *      subjects (Animal/Bird/Car/Bike/Plane/Train) at 0x03028b2c, 0x03080eb4,
 *      and 0x03080f00 — and skips non-human ROI queries under SUBJECT AUTO at
 *      0x03028a94. Four small hooks unlock native hardware ROI metering across
 *      all subject classes and SUBJECT AUTO in both Stills and Movie.
 *
 *   2. Subject Highlight Protection (SUBJECT AE = HL PROTECT):
 *      Hooks Still AE (0x030355fc) and Movie AE (0x0305a1d8) around 0x0303328c.
 *      Projects the active tracked subject box onto the live 16x16 hardware
 *      Y/R/G/B grids (req + 0x50..0x68) and primary ROI[1] (req + 0xb0..0xc8),
 *      pulling target BV upward (darker exposure, max -2.0 EV) only when the
 *      tracked subject itself approaches highlight clipping (+2.10 EV headroom).
 *
 *   3. Fast Controls (FAST CONTROLS = ON):
 *      Hooks 0x0140d148 (key-repeat timer configurator) and immediately scales
 *      active rows in 0x01c52110 (82 x 0x28 B) for 2x snappier AF joystick,
 *      menu scrolling, and playback scrubbing (cleanly restored on OFF).
 *
 *   4. In-Place AArch64 CLZ Math Speedups (always-on, zero-trampoline, bit-exact):
 *      Replaces four 1-bit shift-loop logarithms (0x02f76cf8, 0x02f76d58,
 *      0x031016e4, 0x03101744) with single-cycle CLZ. Each loop runs only for
 *      inputs above 1 and leaves just the count live, so the result is the same
 *      for every input. The stock integer square root 0x02f771c4 is left alone:
 *      its 32-bit products wrap (185363 returns 92682), so no correct
 *      replacement returns the same values.
 *
 * Trampolines occupy 0x03196d50..0x03196dbf (7 x 16 B), clear of af_tune
 * (0x03196af0..0x03196d3f) and power_osd (0x03196d40..0x03196d4f).
 * 100% RAM-only, integer-only (-mgeneral-regs-only), wait-free.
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
#define PERF_TRAMP_BASE          0x03196d50ul
#define PERF_TRAMP_SIZE          16ul
#define PERF_TRAMP_LDR_X16       0x58000050u
#define PERF_TRAMP_BR_X16        0xd61f0200u
#define PERF_HOOK_COUNT          7u

#define SITE_AE_ROI_QUERY        0x03028ad4ul
#define OLD_AE_ROI_QUERY         0x9405160bu /* bl 0x0316e300 */

#define SITE_AE_ROI_ENABLE       0x03028b2cul
#define OLD_AE_ROI_ENABLE        0x97fd7062u /* bl 0x02f84cb4 */

#define SITE_AE_GATE_ENABLE      0x03080eb4ul
#define OLD_AE_GATE_ENABLE       0x12001c28u /* and w8, w1, #0xff */

#define SITE_AE_GATE_ACTIVE      0x03080f00ul
#define OLD_AE_GATE_ACTIVE       0x12001c28u /* and w8, w1, #0xff */

#define SITE_AE_HL_STILL         0x030355fcul
#define OLD_AE_HL_STILL          0x97fff724u /* bl 0x0303328c */

#define SITE_AE_HL_MOVIE         0x0305a1d8ul
#define OLD_AE_HL_MOVIE          0x97ff642du /* bl 0x0303328c */

#define SITE_KEY_REPEAT          0x0140d148ul
#define OLD_KEY_REPEAT           0xa9be7bfdu /* stp x29, x30, [sp, #-0x20]! */

#define XH2_FN_AE_ROI_QUERY      0x0316e300ul
#define XH2_FN_AE_HL_GUARD       0x0303328cul
#define XH2_FN_KERNEL_GET_TICK   0x014cf678ul

#define XH2_KEY_TABLE_BASE       0x01c52110ul
#define XH2_KEY_TABLE_STRIDE     0x28u
#define XH2_KEY_TABLE_ROWS       82u

#define HL_PROTECT_HEADROOM_CEV  210   /* +2.10 EV headroom above 18% gray */
#define HL_PROTECT_MAX_PULL_CEV  200   /* cap darkening pull at -2.00 EV */
#define HL_PROTECT_STALE_TICKS   50u   /* 500 ms at 100 Hz kernel tick */

#define FAST_CTRL_MIN_DELAY_MS   125u  /* 5 x 25 ms ticks */
#define FAST_CTRL_MIN_INTVL_MS   25u   /* 1 x 25 ms tick (40 Hz) */
#define FAST_CTRL_MIN_DELAY_TK   5u
#define FAST_CTRL_MIN_INTVL_TK   1u

enum {
    PERF_TRAMP_WRITTEN = 1,
    PERF_TRAMP_NOT_WRITABLE,
    PERF_TRAMP_SLOT_NOT_ZERO,
    PERF_TRAMP_ALREADY_WRITTEN,
    PERF_TRAMP_WRITE_FAILED,
};

struct FM_PerfAe {
    u32 installed;            /* +0x00 */
    u32 ae_roi_auto_fixed;    /* +0x04 */
    u32 ae_roi_unlocked;      /* +0x08 */
    u32 ae_gate_unlocked;     /* +0x0c */
    u32 hl_protect_checks;    /* +0x10 */
    u32 hl_protect_pulled;    /* +0x14 */
    u32 key_repeat_scaled;    /* +0x18 */
    u32 math_patched;         /* +0x1c */
    FM_FocusPatchResult hook[PERF_HOOK_COUNT];
    FM_FocusPatchResult trampoline[PERF_HOOK_COUNT];
};

struct FM_PerfAe FM_perfAe;

_Static_assert(__builtin_offsetof(struct FM_PerfAe, ae_gate_unlocked) == 0x0c, "ae_gate_unlocked");

static u8 savedKeyTicks[XH2_KEY_TABLE_ROWS][2];
static u8 savedKeyValid[XH2_KEY_TABLE_ROWS];

/* ---- All-Subject AE hooks ----------------------------------------------- */

void FM_PerfAe_roiQuery(void *q_ptr, void *a1, void *a2, u64 flags_2f0)
{
    typedef void (*roi_query_fn)(void *, void *, void *);
    if (q_ptr != 0 && FM_FocusTune_currentSubjectAe(0u) != 0 && (flags_2f0 & 0x3f0ul) != 0ul) {
        volatile u8 *q = (volatile u8 *)q_ptr;
        if ((flags_2f0 & (1ul << 4)) != 0ul) { /* Animal */
            *(volatile u16 *)(q + 0x08u) |= 0x04u;
            *(volatile u16 *)(q + 0x0au) |= 0x02u;
        }
        if ((flags_2f0 & (1ul << 5)) != 0ul)   /* Bird */
            *(volatile u16 *)(q + 0x0cu) |= 0x02u;
        if ((flags_2f0 & (1ul << 6)) != 0ul)   /* Car */
            *(volatile u16 *)(q + 0x06u) |= 0x02u;
        if ((flags_2f0 & (1ul << 7)) != 0ul)   /* Motorcycle & Bike */
            *(volatile u16 *)(q + 0x02u) |= 0x02u;
        if ((flags_2f0 & (1ul << 8)) != 0ul)   /* Airplane */
            *(volatile u16 *)(q + 0x0eu) |= 0x02u;
        if ((flags_2f0 & (1ul << 9)) != 0ul)   /* Train */
            *(volatile u16 *)(q + 0x10u) |= 0x02u;
        if ((flags_2f0 & 0xful) != 0ul)
            FM_perfAe.ae_roi_auto_fixed++;
    }
    ((roi_query_fn)XH2_FN_AE_ROI_QUERY)(q_ptr, a1, a2);
}

/* Site 0x03028ad4 (bl 0x0316e300): x20 holds af_ctx_flags_2f0. */
__attribute__((naked)) void FM_PerfAe_roiQueryVeneer(void)
{
    __asm__ volatile(
        "mov x3, x20\n"
        "b   FM_PerfAe_roiQuery\n"
    );
}

/* Site 0x03028b2c (bl 0x02f84cb4): allow all 10 subject bits (0x3ff) when SUBJECT AE != OFF. */
u32 FM_PerfAe_roiEnableVeneer(u64 flags_2f0)
{
    if (FM_FocusTune_currentSubjectAe(0u) != 0) {
        if ((flags_2f0 & 0x3fful) != 0ul) {
            if ((flags_2f0 & 0xful) == 0ul)
                FM_perfAe.ae_roi_unlocked++;
            return 1u;
        }
        return 0u;
    }
    return (flags_2f0 & 0xful) != 0ul ? 1u : 0u;
}

/* Helper called from gate veneers (never touches flags; returns 1 if SUBJECT AE != OFF).
 * Wait-free single load of FM_afTune.flags bits [29:28]. */
extern struct { volatile u32 flags; } FM_afTune;

/* Site 0x03080eb4 (and w8, w1, #0xff): if SUBJECT AE != OFF and ROI count w8 != 0,
 * force w0 = 1 so 0x03080df0 runs normal P/A/S/M table checks for non-human subjects. */
__attribute__((naked)) void FM_PerfAe_gateEnableVeneer(void)
{
    __asm__ volatile(
        "and  w8, w1, #0xff\n"          /* displaced stock instruction */
        "cbz  w8, 1f\n"
        "cbnz w0, 1f\n"
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16]\n"
        "tst  w17, #0x30000000\n"       /* bits 29:28 = SUBJECT AE */
        "b.eq 1f\n"
        "mov  w0, #1\n"
        "adrp x16, FM_perfAe\n"
        "add  x16, x16, :lo12:FM_perfAe\n"
        "ldr  w17, [x16, #0x0c]\n"
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x0c]\n"
        "1:\n"
        "ldr  x16, 2f\n"
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x03080eb8\n"
    );
}

/* Site 0x03080f00 (and w8, w1, #0xff): identical active gate unlock for non-human subjects. */
__attribute__((naked)) void FM_PerfAe_gateActiveVeneer(void)
{
    __asm__ volatile(
        "and  w8, w1, #0xff\n"          /* displaced stock instruction */
        "cbz  w8, 1f\n"
        "cbnz w0, 1f\n"
        "adrp x16, FM_afTune\n"
        "add  x16, x16, :lo12:FM_afTune\n"
        "ldr  w17, [x16]\n"
        "tst  w17, #0x30000000\n"       /* bits 29:28 = SUBJECT AE */
        "b.eq 1f\n"
        "mov  w0, #1\n"
        "adrp x16, FM_perfAe\n"
        "add  x16, x16, :lo12:FM_perfAe\n"
        "ldr  w17, [x16, #0x0c]\n"
        "add  w17, w17, #1\n"
        "str  w17, [x16, #0x0c]\n"
        "1:\n"
        "ldr  x16, 2f\n"
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x03080f04\n"
    );
}

/* ---- Subject Highlight Protection (Still 0x030355fc & Movie 0x0305a1d8) - */

static inline s16 clamp_s16(s32 v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (s16)v;
}

static void update_peak(s32 *peak, const volatile s16 *grid, u32 idx)
{
    if (grid == 0)
        return;
    s32 v = (s32)grid[idx];
    if (v > *peak)
        *peak = v;
}

void FM_PerfAe_hlGuardVeneer(void *req_ctx, void *ae_work, void *hl_out)
{
    typedef void (*hl_guard_fn)(void *, void *, void *);
    typedef int (*tick_fn)(u32 *);
    ((hl_guard_fn)XH2_FN_AE_HL_GUARD)(req_ctx, ae_work, hl_out);

    if (FM_FocusTune_currentSubjectAe(0u) < 2 || req_ctx == 0 || hl_out == 0)
        return;

    const volatile u8 *req = (const volatile u8 *)req_ctx;
    volatile u8 *out = (volatile u8 *)hl_out;
    u32 face_active = *(const volatile u32 *)(req + 0x9cu);

    FM_SubjectBoxSnapshot snap;
    FM_FocusTune_readSubjectBoxes(&snap);
    u32 now = 0u;
    ((tick_fn)XH2_FN_KERNEL_GET_TICK)(&now);

    const FM_SubjectBox *active_box = 0;
    if (snap.count > 0u && (u32)(now - snap.ticks) <= HL_PROTECT_STALE_TICKS) {
        u32 n = snap.count > FM_SUBJECT_BOX_MAX ? FM_SUBJECT_BOX_MAX : snap.count;
        for (u32 i = 0u; i < n; ++i) {
            if (snap.boxes[i].active != 0u) {
                active_box = &snap.boxes[i];
                break;
            }
        }
        if (active_box == 0)
            active_box = &snap.boxes[0];
    }

    s32 peak_bv = -32768;
    if (active_box != 0 && active_box->x2 > active_box->x1 && active_box->y2 > active_box->y1) {
        u32 c1 = ((u32)active_box->x1 * 16u) / 10000u;
        u32 c2 = ((u32)active_box->x2 * 16u) / 10000u;
        u32 r1 = ((u32)active_box->y1 * 16u) / 10000u;
        u32 r2 = ((u32)active_box->y2 * 16u) / 10000u;
        if (c1 > 15u) c1 = 15u;
        if (c2 > 15u) c2 = 15u;
        if (r1 > 15u) r1 = 15u;
        if (r2 > 15u) r2 = 15u;
        if (c2 < c1) c2 = c1;
        if (r2 < r1) r2 = r1;

        const volatile s16 *y_grid = *(const volatile s16 *const volatile *)(req + 0x50u);
        const volatile s16 *r_grid = *(const volatile s16 *const volatile *)(req + 0x58u);
        const volatile s16 *g_grid = *(const volatile s16 *const volatile *)(req + 0x60u);
        const volatile s16 *b_grid = *(const volatile s16 *const volatile *)(req + 0x68u);

        for (u32 r = r1; r <= r2; ++r) {
            u32 row_off = r * 16u;
            for (u32 c = c1; c <= c2; ++c) {
                u32 idx = row_off + c;
                update_peak(&peak_bv, y_grid, idx);
                update_peak(&peak_bv, r_grid, idx);
                update_peak(&peak_bv, g_grid, idx);
                update_peak(&peak_bv, b_grid, idx);
            }
        }
    }

    if (face_active != 0u) {
        const volatile s16 *roi_y = *(const volatile s16 *const volatile *)(req + 0xb0u);
        const volatile s16 *roi_r = *(const volatile s16 *const volatile *)(req + 0xb8u);
        const volatile s16 *roi_g = *(const volatile s16 *const volatile *)(req + 0xc0u);
        const volatile s16 *roi_b = *(const volatile s16 *const volatile *)(req + 0xc8u);
        /* Index 1 is primary subject ROI (index 0 is spot/AF point). */
        update_peak(&peak_bv, roi_y, 1u);
        update_peak(&peak_bv, roi_r, 1u);
        update_peak(&peak_bv, roi_g, 1u);
        update_peak(&peak_bv, roi_b, 1u);
    }

    if (peak_bv <= -30000)
        return;

    FM_perfAe.hl_protect_checks++;

    s32 bv_multi = (s32)*(const volatile s16 *)(out + 0x244u);
    s32 bv_face  = (s32)*(const volatile s16 *)(out + 0x246u);
    s32 cur_bv   = (face_active != 0u) ? bv_face : bv_multi;
    s32 needed_bv = peak_bv - HL_PROTECT_HEADROOM_CEV;
    s32 delta = needed_bv - cur_bv;
    if (delta <= 0)
        return;
    if (delta > HL_PROTECT_MAX_PULL_CEV)
        delta = HL_PROTECT_MAX_PULL_CEV;

    *(volatile s16 *)(out + 0x244u) = clamp_s16(bv_multi + delta);
    if (face_active != 0u) {
        *(volatile s16 *)(out + 0x246u) = clamp_s16(bv_face + delta);
        s32 bv_copy = (s32)*(const volatile s16 *)(out + 0x248u);
        *(volatile s16 *)(out + 0x248u) = clamp_s16(bv_copy + delta);
    }
    FM_perfAe.hl_protect_pulled++;
}

/* ---- Fast Controls (Key-Repeat Speedup) --------------------------------- */

u64 FM_PerfAe_adjustKeyRepeat(u32 key, u32 delay_ms, u32 interval_ms)
{
    (void)key;
    if (FM_FocusTune_currentOption(FM_FOCUS_OPT_FAST_CTRL) != 0) {
        if (delay_ms > FAST_CTRL_MIN_DELAY_MS) {
            delay_ms >>= 1;
            if (delay_ms < FAST_CTRL_MIN_DELAY_MS)
                delay_ms = FAST_CTRL_MIN_DELAY_MS;
        }
        if (interval_ms > FAST_CTRL_MIN_INTVL_MS) {
            interval_ms >>= 1;
            if (interval_ms < FAST_CTRL_MIN_INTVL_MS)
                interval_ms = FAST_CTRL_MIN_INTVL_MS;
        }
        FM_perfAe.key_repeat_scaled++;
    }
    return (u64)delay_ms | ((u64)interval_ms << 32);
}

/* Site 0x0140d148 (stp x29, x30, [sp, #-0x20]!): adjust (w1=delay_ms, w2=interval_ms)
 * cleanly on a temporary frame, restore SP/x29/x30, execute displaced stp, and resume 0x0140d14c. */
__attribute__((naked)) void FM_PerfAe_keyRepeatVeneer(void)
{
    __asm__ volatile(
        "stp x29, x30, [sp, #-0x20]!\n"
        "mov x29, sp\n"
        "str x0, [sp, #0x10]\n"
        "bl  FM_PerfAe_adjustKeyRepeat\n"
        "mov w1, w0\n"
        "lsr x2, x0, #32\n"
        "ldr x0, [sp, #0x10]\n"
        "ldp x29, x30, [sp], #0x20\n"
        "stp x29, x30, [sp, #-0x20]!\n" /* displaced stock instruction at 0x0140d148 */
        "ldr x16, 1f\n"
        "br  x16\n"
        ".balign 8\n"
        "1: .quad 0x0140d14c\n"
    );
}

void FM_PerfAe_onFastControlsChanged(u32 enabled)
{
    volatile u8 *tbl = (volatile u8 *)XH2_KEY_TABLE_BASE;
    for (u32 i = 0u; i < XH2_KEY_TABLE_ROWS; ++i) {
        volatile u8 *row = tbl + i * XH2_KEY_TABLE_STRIDE;
        if (enabled != 0u) {
            u8 d = row[0x26u];
            u8 iv = row[0x27u];
            if (d == 0u && iv == 0u)
                continue;
            if (savedKeyValid[i] == 0u) {
                savedKeyTicks[i][0] = d;
                savedKeyTicks[i][1] = iv;
                savedKeyValid[i] = 1u;
            }
            u8 sd = savedKeyTicks[i][0];
            u8 si = savedKeyTicks[i][1];
            if (sd > FAST_CTRL_MIN_DELAY_TK) {
                sd >>= 1;
                if (sd < FAST_CTRL_MIN_DELAY_TK)
                    sd = FAST_CTRL_MIN_DELAY_TK;
            }
            if (si > FAST_CTRL_MIN_INTVL_TK) {
                si >>= 1;
                if (si < FAST_CTRL_MIN_INTVL_TK)
                    si = FAST_CTRL_MIN_INTVL_TK;
            }
            row[0x26u] = sd;
            row[0x27u] = si;
        } else if (savedKeyValid[i] != 0u) {
            if (row[0x26u] != 0u || row[0x27u] != 0u) {
                row[0x26u] = savedKeyTicks[i][0];
                row[0x27u] = savedKeyTicks[i][1];
            }
            savedKeyValid[i] = 0u;
        }
    }
}

/* ---- In-Place AArch64 CLZ Math Speedups (0 trampolines, bit-exact) ------ */

static int patch_inplace_block(u64 addr, const u32 *expected, const u32 *replacement, u32 count)
{
    const u64 page = addr & ~4095ul;
    u64 par = FM_FocusPatch_translate(page);
    if ((par & 1ul) || (par & 0x0000fffffffff000ul) != page)
        return 0;
    const u64 end_page = (addr + (u64)count * 4ul - 1ul) & ~4095ul;
    if (end_page != page) {
        u64 par2 = FM_FocusPatch_translate(end_page);
        if ((par2 & 1ul) || (par2 & 0x0000fffffffff000ul) != end_page)
            return 0;
    }

    volatile u32 *dst = (volatile u32 *)addr;
    int all_new = 1;
    int all_old = 1;
    for (u32 i = 0u; i < count; ++i) {
        u32 cur = dst[i];
        if (cur != replacement[i])
            all_new = 0;
        if (cur != expected[i])
            all_old = 0;
    }
    if (all_new)
        return 1;
    if (!all_old)
        return 0;

    for (u32 i = 0u; i < count; ++i)
        dst[i] = replacement[i];
    FM_FocusPatch_syncCode(addr, (u64)count * 4ul);
    return 1;
}

static void install_math_speedups(void)
{
    /* Shared 6-word shift loop in s53c_logarithm64 (0x02f76cf8),
     * logarithm64_x1000 (0x031016e4), and logarithm64_x10000 (0x03101744). */
    static const u32 old_log64[6] = {
        0xaa0003e2u, /* mov x2, x0 */
        0xd2800003u, /* mov x3, #0 */
        0xd341fc42u, /* lsr x2, x2, #1 */
        0x91000463u, /* add x3, x3, #1 */
        0xf100045fu, /* cmp x2, #1 */
        0x54ffffa8u, /* b.hi -12 */
    };
    static const u32 new_log64[6] = {
        0xdac01002u, /* clz x2, x0 */
        0xd28007e3u, /* mov x3, #63 */
        0xcb020063u, /* sub x3, x3, x2 */
        0xd503201fu, /* nop */
        0xd503201fu, /* nop */
        0xd503201fu, /* nop */
    };

    /* 7-word shift loop in s53c_logarithm32 (0x02f76d58). */
    static const u32 old_log32[7] = {
        0x2a0003e3u, /* mov w3, w0 */
        0x52800002u, /* mov w2, #0 */
        0x53017c63u, /* lsr w3, w3, #1 */
        0x2a0203e4u, /* mov w4, w2 */
        0x11000442u, /* add w2, w2, #1 */
        0x7100047fu, /* cmp w3, #1 */
        0x54ffff88u, /* b.hi -16 */
    };
    static const u32 new_log32[7] = {
        0x5ac01003u, /* clz w3, w0 */
        0x528003e2u, /* mov w2, #31 */
        0x4b030042u, /* sub w2, w2, w3 */
        0x51000444u, /* sub w4, w2, #1 */
        0xd503201fu, /* nop */
        0xd503201fu, /* nop */
        0xd503201fu, /* nop */
    };

    u32 ok = 0u;
    ok += (u32)patch_inplace_block(0x02f76cf8ul, old_log64, new_log64, 6u);
    ok += (u32)patch_inplace_block(0x02f76d58ul, old_log32, new_log32, 7u);
    ok += (u32)patch_inplace_block(0x031016e4ul, old_log64, new_log64, 6u);
    ok += (u32)patch_inplace_block(0x03101744ul, old_log64, new_log64, 6u);
    FM_perfAe.math_patched = ok;
}

/* ---- Trampoline & hook installation ------------------------------------- */

static void write_tramp(u32 index, u64 veneer)
{
    FM_FocusPatchResult *res = &FM_perfAe.trampoline[index];
    const u64 addr = PERF_TRAMP_BASE + PERF_TRAMP_SIZE * (u64)index;
    volatile u32 *slot = (volatile u32 *)addr;
    const u64 page = addr & ~4095ul;

    res->word = 0u;
    res->par = FM_FocusPatch_translate(page);
    if ((res->par & 1ul) || (res->par & 0x0000fffffffff000ul) != page) {
        res->result = PERF_TRAMP_NOT_WRITABLE;
        return;
    }
    if (slot[0] == PERF_TRAMP_LDR_X16 && slot[1] == PERF_TRAMP_BR_X16 &&
        slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32)) {
        res->word = slot[0];
        res->result = PERF_TRAMP_ALREADY_WRITTEN;
        return;
    }
    for (u32 i = 0u; i < 4u; ++i) {
        if (slot[i] != 0u) {
            res->word = slot[i];
            res->result = PERF_TRAMP_SLOT_NOT_ZERO;
            return;
        }
    }
    slot[0] = PERF_TRAMP_LDR_X16;
    slot[1] = PERF_TRAMP_BR_X16;
    slot[2] = (u32)veneer;
    slot[3] = (u32)(veneer >> 32);
    FM_FocusPatch_syncCode(addr, PERF_TRAMP_SIZE);
    res->word = slot[0];
    res->result = (slot[0] == PERF_TRAMP_LDR_X16) ? PERF_TRAMP_WRITTEN : PERF_TRAMP_WRITE_FAILED;
}

void FM_PerfAe_start(void)
{
    const struct {
        u64 site;
        u32 old_word;
        u32 link;
        u64 veneer;
    } specs[PERF_HOOK_COUNT] = {
        {SITE_AE_ROI_QUERY,   OLD_AE_ROI_QUERY,   1u, (u64)FM_PerfAe_roiQueryVeneer},
        {SITE_AE_ROI_ENABLE,  OLD_AE_ROI_ENABLE,  1u, (u64)FM_PerfAe_roiEnableVeneer},
        {SITE_AE_GATE_ENABLE, OLD_AE_GATE_ENABLE, 0u, (u64)FM_PerfAe_gateEnableVeneer},
        {SITE_AE_GATE_ACTIVE, OLD_AE_GATE_ACTIVE, 0u, (u64)FM_PerfAe_gateActiveVeneer},
        {SITE_AE_HL_STILL,    OLD_AE_HL_STILL,    1u, (u64)FM_PerfAe_hlGuardVeneer},
        {SITE_AE_HL_MOVIE,    OLD_AE_HL_MOVIE,    1u, (u64)FM_PerfAe_hlGuardVeneer},
        {SITE_KEY_REPEAT,     OLD_KEY_REPEAT,     0u, (u64)FM_PerfAe_keyRepeatVeneer},
    };

    for (u32 i = 0u; i < PERF_HOOK_COUNT; ++i) {
        write_tramp(i, specs[i].veneer);
        u32 tr = FM_perfAe.trampoline[i].result;
        if (tr == PERF_TRAMP_WRITTEN || tr == PERF_TRAMP_ALREADY_WRITTEN) {
            const FM_FocusPatchHook hook = {
                specs[i].site,
                PERF_TRAMP_BASE + PERF_TRAMP_SIZE * (u64)i,
                specs[i].old_word,
                specs[i].link,
            };
            FM_FocusPatch_apply(&hook, &FM_perfAe.hook[i]);
        }
    }

    install_math_speedups();
    FM_perfAe.installed = 1u;
}
