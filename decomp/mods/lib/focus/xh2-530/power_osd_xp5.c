/* X-H2 5.30 Live-View real-time Power, Voltage-Sag, Runtime & Thermal OSD.
 *
 * Combines two complementary temporal signals for sub-second load visibility
 * alongside true coulomb-counted power:
 *   1. 4 Hz (250 ms) exact-timestamp SPI2 polling on UI task 1 (0x013d805c) of
 *      active battery RemainingCapacity (reg 0x30/70/77) and 10-bit voltage ADC
 *      (reg 0x03/04/05), handed off via a single wait-free 64-bit atomic word.
 *      Eliminates stock's 5-second reg 0x30 poll lag and computes instant
 *      step-to-step W/mA with real-time staleness decay between 1 mAh ticks.
 *   2. Sub-second voltage-sag load indicator (0.01 V pack voltage + dV sag in
 *      mV against a slow-tracking resting baseline), reacting within 250 ms
 *      when AF-C motor, IBIS, EVF, boost, or video recording pulls current.
 *   3. Steady 24 s rolling average power (avg:X.XW) + remaining runtime ETA
 *      (~XhYYm / CHG ~XhYYm) + live multi-sensor thermals from stock RAM caches
 *      (0x02201c58..0x02201c62: CPU board, SoC/CMOS die, body NTC, CFexpress).
 *
 * Hooks Fujifilm's Live-View overlay pass uilib_draw_overlays (0x05091c10,
 * called at both 0x0508ba48 and 0x0508d008, trampoline slot 45 at 0x03196d40)
 * and renders via uilib_draw_widget (0x050840f8) matching Fujifilm's verified
 * Live-View template 0x054b30c8 (type 0x11 ASCII, top Z-layer +0x48 = 1,
 * 75% dark background strip, 100% black outline).
 *
 * 100% RAM-only, integer-only (-mgeneral-regs-only), wait-free draw path,
 * zero overhead when OFF.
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

/* ---- Verified xh2-530 addresses ----------------------------------------- */
#define SITE_UILIB_OVERLAY         0x05091c10ul
#define OLD_UILIB_OVERLAY          0xb0ff42c0u /* adrp x0, #0x38ea000 */
#define XH2_UILIB_OVERLAY_FLAG     0x038ea090ul
#define XH2_FN_UILIB_OVERLAY_IMPL  0x05091b64ul
#define XH2_FN_UILIB_SET_Z         0x05081d44ul /* void (u32 z_priority) */
#define XH2_FN_UILIB_SET_TAG       0x05082cf8ul /* void (s32 tag) -> 0x04eca08b */
#define XH2_FN_UILIB_CLEAR_TAG     0x05082d0cul /* void (void)    -> 0x04eca08b = 0 */
#define XH2_FN_UILIB_DRAW_AF_BOX   0x050817acul /* Fujifilm OpenVG AF/subject box -> 0x0548f3e0 */
#define XH2_FN_UILIB_DRAW_WIDGET   0x050840f8ul
#define XH2_FN_SPI2_READ_RAW       0x013d805cul /* int (u32 reg, u16 *out) */
#define XH2_FN_KERNEL_GET_TICK     0x014cf678ul /* int (u32 *out) */

#define XH2_UILIB_TEXT_READY       0x04f7af40ul
#define XH2_UILIB_SCREEN_W         0x04f7c5b8ul /* u16: 900 LCD / 1600 EVF / 1920 HDMI */
#define XH2_UILIB_SCREEN_H         0x04eca044ul /* u16: 600 LCD / 1200 EVF / 1080 HDMI */
#define XH2_UI_MODE_ADDR           0x026b8860ul /* 3 = REC / Live View */
#define XH2_UI_MODE_REC            3u
#define XH2_MENU_ACTIVE_ADDR       0x024303d8ul /* 0 = menu closed */

/* Stock SPI2 power-controller RAM caches (xh2-530 segment-4: 0x013d82c4,
 * 0x013d832c, 0x013d8508, 0x013da024, 0x013da2f0). */
#define XH2_BATT_INST_BASE         0x020795f0ul /* u32[3]: body, grip1, grip2 */
#define XH2_BATT_VADC_BASE         0x02079616ul /* u16[3]: 10-bit ADC (reg 3/4/5) */
#define XH2_BATT_REG40_ADDR        0x0207966cul /* u16: reg 0x40 (bit 7 = USB supply) */
#define XH2_BATT_REG41_ADDR        0x0207966eul /* u16: reg 0x41 (bit 14 = USB charge) */
#define XH2_BATT_TEMP_BODY_DK      0x020796b0ul /* u16: 0.1 K (reg 0x32) */
#define XH2_BATT_TEMP_GRIP1_DK     0x020796b4ul /* u16: 0.1 K (reg 0x72) */
#define XH2_BATT_TEMP_GRIP2_DK     0x020796b6ul /* u16: 0.1 K (reg 0x79) */
#define XH2_BATT_PCT_BASE          0x020796d0ul /* u16[3]: clamped 0..100 % */
#define XH2_BATT_FULL_MAH_BASE     0x020796d6ul /* u16[3]: reg 0x2f/6f/76 */
#define XH2_BATT_REM_MAH_BASE      0x020796dcul /* u16[3]: reg 0x30/70/77 */

/* Stock multi-sensor thermal caches (xh2-530 segment-4: 0x014ad948, 0x014adf5c,
 * 0x014ae020, 0x014ae658, 0x014ae718; all u16 in 0.1 C). */
#define XH2_THERM_CPU_BOARD_DC     0x02201c58ul /* SoC/CPU board NTC */
#define XH2_THERM_AUX_BOARD_DC     0x02201c5aul /* Secondary board NTC */
#define XH2_THERM_BODY_NTC_DC      0x02201c5cul /* Body/grip NTC */
#define XH2_THERM_SOC_DIE_DC       0x02201c5eul /* SoC/CMOS die (0xff0 = N/A) */
#define XH2_THERM_CFX_CARD_DC      0x02201c62ul /* CFexpress SMART temp (0 = N/A) */

/* Trampoline slot 45 (clear of af_tune slots 0..44 at 0x03196af0..0x03196d3f). */
#define POWER_OSD_TRAMP_ADDR       0x03196d40ul
#define POWER_OSD_TRAMP_SIZE       16ul
#define POWER_OSD_LDR_X16          0x58000050u
#define POWER_OSD_BR_X16           0xd61f0200u

/* 10-bit battery voltage ADC scaling: 12000 mV full-scale (~11.7 mV/LSB). */
#define XH2_BATT_VADC_FULL_MV      12000u

#define POWER_OSD_HISTORY_LEN      24u /* ~24 s sliding window at 1 s spacing */
#define POWER_OSD_LINE_BYTES       64u

struct FM_PowerSample {
    u32 ticks;
    u16 rem_mah;
    u16 v_mv;
};

/* Stock 0x68-byte UILIB draw widget descriptor (verified against 0x050840f8
 * and Fujifilm's Live-View overlay template at 0x054b30c8). */
struct uilib_widget {
    u64 f00;
    u64 id;            /* +0x08: 0 for type 0x11 ASCII */
    const char *text;  /* +0x10: NUL-terminated ASCII (type 0x11) */
    u32 type;          /* +0x18: 0x11 = ASCII text */
    s16 x;             /* +0x1c */
    s16 y;             /* +0x1e */
    u16 clip_x;        /* +0x20 */
    u16 clip_y;        /* +0x22 */
    u16 w;             /* +0x24: 0 in stock type 0x11 overlays */
    u16 h;             /* +0x26: 0 in stock type 0x11 overlays */
    s16 max_width;     /* +0x28: 640 in 0x054b30c8 */
    u16 pad_2a;        /* +0x2a: 40 in 0x054b30c8 */
    u32 h_align;       /* +0x2c: 0=left */
    u32 v_align;       /* +0x30: 0=top */
    s16 clip_off_x;    /* +0x34 */
    s16 clip_off_y;    /* +0x36 */
    u16 clip_w;        /* +0x38 */
    u16 clip_h;        /* +0x3a */
    u16 font_w;        /* +0x3c */
    u16 font_h;        /* +0x3e */
    u32 line_h;        /* +0x40 */
    u16 scale_x;       /* +0x44: 0 -> 100% */
    u16 scale_y;       /* +0x46: 0 -> 100% */
    u8  z_priority;    /* +0x48: 1 = top overlay Z-layer (%ip via 0x05081d44) */
    u8  pad_49[3];
    u8  fg_a, fg_b, fg_g, fg_r; /* +0x4c..+0x4f (a in 0..100%) */
    u8  bg_a, bg_b, bg_g, bg_r; /* +0x50..+0x53 (built-in background strip) */
    u8  ol_a, ol_b, ol_g, ol_r; /* +0x54..+0x57 (outline) */
    u16 f58;           /* +0x58 */
    u16 pad_5a;        /* +0x5a */
    u32 f5c;           /* +0x5c */
    u32 f60;           /* +0x60 */
    u32 f64;           /* +0x64 */
};
_Static_assert(sizeof(struct uilib_widget) == 0x68, "uilib_widget layout");

struct FM_PowerOsdState {
    u32 installed;
    u32 draw_calls;
    u32 poll_calls;
    u32 sample_calls;
    u32 active_slot;
    u32 usb_pwr;
    u32 rem_mah;
    u32 full_mah;
    u32 pct;
    u32 vadc;
    u32 v_mv;
    u32 v_base_mv;      /* slow-tracking resting voltage envelope (mV) */
    u32 v_base_ticks;
    u32 sag_mv;         /* instantaneous voltage sag below resting baseline (mV) */
    s32 bat_temp_dc;    /* battery temperature in 0.1 C */
    s32 cpu_temp_dc;    /* SoC/CPU board NTC in 0.1 C */
    s32 soc_temp_dc;    /* SoC/CMOS die temp in 0.1 C */
    s32 body_temp_dc;   /* body/grip NTC in 0.1 C */
    s32 cfx_temp_dc;    /* CFexpress SMART temp in 0.1 C */
    s32 step_ma;        /* latest exact 1-mAh step current (+discharge / -charge) */
    s32 inst_ma;        /* live displayed current (step_ma with staleness decay) */
    s32 inst_mw;        /* live displayed power (mW) */
    u32 step_valid;
    u32 last_step_ticks;
    u32 last_step_mah;
    u32 last_step_vmv;
    s32 avg_ma;         /* 24 s rolling average current (mA) */
    s32 avg_mw;         /* 24 s rolling average power (mW) */
    u32 power_valid;
    u32 last_sample_ticks;
    u32 last_poll_ticks;
    u32 hist_head;
    u32 hist_count;
    FM_FocusPatchResult trampoline;
    FM_FocusPatchResult hook;
    struct FM_PowerSample history[POWER_OSD_HISTORY_LEN];
    char line1[POWER_OSD_LINE_BYTES];
    char line2[POWER_OSD_LINE_BYTES];
};

struct FM_PowerOsdState FM_powerOsd;

/* Wait-free atomic 64-bit handoff from UI task 1 (FM_PowerOsd_poll) to UILIB
 * draw (FM_PowerOsd_draw):
 *   [15:0]  rem_mah
 *   [25:16] vadc (10-bit)
 *   [27:26] slot (0..2)
 *   [28]    valid
 *   [63:32] poll_ticks */
static volatile u64 powerOsdLivePack;
static volatile u32 powerOsdInDraw;
static volatile u32 powerOsdResetSeq;
static u32 powerOsdSeenDrawResetSeq;

/* ---- Small freestanding integer ASCII formatters ------------------------ */

static char *put_ch(char *p, char *end, char c)
{
    if (p < end)
        *p++ = c;
    return p;
}

static char *put_str(char *p, char *end, const char *s)
{
    while (*s && p < end)
        *p++ = *s++;
    return p;
}

static char *put_uint(char *p, char *end, u32 val)
{
    char tmp[12];
    u32 n = 0u;
    do {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    } while (val != 0u && n < sizeof(tmp));
    while (n > 0u && p < end)
        *p++ = tmp[--n];
    return p;
}

static char *put_watts(char *p, char *end, s32 mw)
{
    if (mw < 0) {
        p = put_ch(p, end, '+'); /* charging */
        mw = -mw;
    }
    u32 tenths_w = ((u32)mw + 50u) / 100u;
    p = put_uint(p, end, tenths_w / 10u);
    p = put_ch(p, end, '.');
    p = put_uint(p, end, tenths_w % 10u);
    p = put_ch(p, end, 'W');
    return p;
}

static char *put_temp_short(char *p, char *end, char tag, s32 dc)
{
    if (dc <= 0 || dc >= 1200)
        return p;
    p = put_ch(p, end, ' ');
    p = put_ch(p, end, tag);
    p = put_uint(p, end, (u32)dc / 10u);
    return p;
}

static char *put_duration(char *p, char *end, u32 mins)
{
    if (mins > 5999u)
        mins = 5999u; /* cap at 99h59m */
    u32 hrs = mins / 60u;
    u32 rem_m = mins % 60u;
    if (hrs > 0u) {
        p = put_uint(p, end, hrs);
        p = put_ch(p, end, 'h');
        if (rem_m < 10u)
            p = put_ch(p, end, '0');
    }
    p = put_uint(p, end, rem_m);
    p = put_ch(p, end, 'm');
    return p;
}

/* ---- Pure metrics & formatting (directly unit-testable) ----------------- */

static void clear_tracking(void)
{
    FM_powerOsd.hist_head = 0u;
    FM_powerOsd.hist_count = 0u;
    FM_powerOsd.power_valid = 0u;
    FM_powerOsd.avg_ma = 0;
    FM_powerOsd.avg_mw = 0;
    FM_powerOsd.step_valid = 0u;
    FM_powerOsd.step_ma = 0;
    FM_powerOsd.inst_ma = 0;
    FM_powerOsd.inst_mw = 0;
    FM_powerOsd.last_step_ticks = 0u;
    FM_powerOsd.last_step_mah = 0u;
    FM_powerOsd.last_step_vmv = 0u;
    FM_powerOsd.v_base_mv = 0u;
    FM_powerOsd.v_base_ticks = 0u;
    FM_powerOsd.sag_mv = 0u;
}

static u32 pick_active_slot(void)
{
    const volatile u32 *inst = (const volatile u32 *)XH2_BATT_INST_BASE;
    const volatile u16 *rem_arr = (const volatile u16 *)XH2_BATT_REM_MAH_BASE;
    if (rem_arr[0] != 0u || inst[0] != 0u)
        return 0u;
    if (rem_arr[1] != 0u || inst[1] != 0u)
        return 1u;
    if (rem_arr[2] != 0u || inst[2] != 0u)
        return 2u;
    return 0u;
}

void FM_PowerOsd_updateMetrics(u32 ticks, u32 slot, u32 usb_pwr, u32 rem_mah,
                               u32 full_mah, u32 pct, u32 vadc,
                               s32 bat_temp_dc, s32 cpu_temp_dc,
                               s32 soc_temp_dc, s32 body_temp_dc,
                               s32 cfx_temp_dc)
{
    /* Auto-reset rolling window and voltage baseline on slot swap or USB toggle. */
    if ((FM_powerOsd.hist_count > 0u || FM_powerOsd.v_base_mv > 0u) &&
        (slot != FM_powerOsd.active_slot || usb_pwr != FM_powerOsd.usb_pwr)) {
        clear_tracking();
    }
    FM_powerOsd.active_slot = slot;
    FM_powerOsd.usb_pwr = usb_pwr;
    FM_powerOsd.rem_mah = rem_mah;
    FM_powerOsd.full_mah = full_mah;
    if (pct == 0u && rem_mah > 0u && full_mah > 0u) {
        u32 calc = (rem_mah * 100u) / full_mah;
        pct = calc > 100u ? 100u : calc;
    }
    FM_powerOsd.pct = pct > 100u ? 100u : pct;
    FM_powerOsd.vadc = vadc & 0x3ffu;
    FM_powerOsd.v_mv = (FM_powerOsd.vadc * XH2_BATT_VADC_FULL_MV) >> 10;
    FM_powerOsd.bat_temp_dc = bat_temp_dc;
    FM_powerOsd.cpu_temp_dc = cpu_temp_dc;
    FM_powerOsd.soc_temp_dc = soc_temp_dc;
    FM_powerOsd.body_temp_dc = body_temp_dc;
    FM_powerOsd.cfx_temp_dc = cfx_temp_dc;

    /* 1. Sub-second resting-voltage envelope & instantaneous sag (mV). */
    u32 v_mv = FM_powerOsd.v_mv;
    if (v_mv > 0u) {
        if (FM_powerOsd.v_base_mv == 0u) {
            FM_powerOsd.v_base_mv = v_mv;
            FM_powerOsd.v_base_ticks = ticks;
        } else if (v_mv >= FM_powerOsd.v_base_mv) {
            /* Fast recovery when load releases (~0.5..1 s). */
            FM_powerOsd.v_base_mv = (FM_powerOsd.v_base_mv + v_mv + 1u) >> 1;
            FM_powerOsd.v_base_ticks = ticks;
        } else {
            /* Gentle depletion tracking (-0.5 mV/s) so real load sags stay clear. */
            u32 dt_base = (u32)(ticks - FM_powerOsd.v_base_ticks);
            if (dt_base >= 200u) {
                u32 drop = dt_base / 200u;
                if (FM_powerOsd.v_base_mv > v_mv + drop)
                    FM_powerOsd.v_base_mv -= drop;
                else
                    FM_powerOsd.v_base_mv = v_mv;
                FM_powerOsd.v_base_ticks = ticks;
            }
        }
        FM_powerOsd.sag_mv = (FM_powerOsd.v_base_mv > v_mv)
                                 ? (FM_powerOsd.v_base_mv - v_mv)
                                 : 0u;
    }

    if (rem_mah == 0u)
        return;

    /* 2. Exact-timestamp 1-mAh step tracker + live staleness decay. */
    if (FM_powerOsd.last_step_mah == 0u) {
        FM_powerOsd.last_step_ticks = ticks;
        FM_powerOsd.last_step_mah = rem_mah;
        FM_powerOsd.last_step_vmv = v_mv ? v_mv : 7400u;
    } else if (rem_mah != FM_powerOsd.last_step_mah) {
        u32 dt_step = (u32)(ticks - FM_powerOsd.last_step_ticks);
        s32 dmah = (s32)FM_powerOsd.last_step_mah - (s32)rem_mah;
        if (dt_step >= 50u) {
            int64_t ma64 = ((int64_t)dmah * 360000ll) / (int64_t)dt_step;
            if (ma64 > 9999ll) ma64 = 9999ll;
            if (ma64 < -9999ll) ma64 = -9999ll;
            FM_powerOsd.step_ma = (s32)ma64;
            FM_powerOsd.step_valid = 1u;
        }
        FM_powerOsd.last_step_ticks = ticks;
        FM_powerOsd.last_step_mah = rem_mah;
        FM_powerOsd.last_step_vmv = v_mv ? v_mv : 7400u;
    }

    if (FM_powerOsd.step_valid) {
        s32 cur_ma = FM_powerOsd.step_ma;
        u32 elapsed = (u32)(ticks - FM_powerOsd.last_step_ticks);
        if (elapsed >= 100u) {
            /* If no new 1 mAh tick arrived in `elapsed`, true draw cannot exceed
             * 360000 / elapsed mA — decay smoothly in real time after bursts! */
            s32 bound = (s32)(360000u / elapsed);
            if (cur_ma > 0 && bound < cur_ma)
                cur_ma = bound;
            else if (cur_ma < 0 && -bound > cur_ma)
                cur_ma = -bound;
        }
        u32 eff_v = v_mv ? v_mv : FM_powerOsd.last_step_vmv;
        if (eff_v == 0u)
            eff_v = 7400u;
        FM_powerOsd.inst_ma = cur_ma;
        FM_powerOsd.inst_mw = (s32)(((int64_t)cur_ma * (int64_t)eff_v) / 1000ll);
    }

    /* 3. Steady 24 s rolling average window (used for avg:X.XW and runtime ETA). */
    int push = 0;
    if (FM_powerOsd.hist_count == 0u) {
        push = 1;
    } else {
        u32 newest_idx = (FM_powerOsd.hist_head + POWER_OSD_HISTORY_LEN - 1u) % POWER_OSD_HISTORY_LEN;
        const struct FM_PowerSample *newest = &FM_powerOsd.history[newest_idx];
        if (rem_mah != newest->rem_mah || (u32)(ticks - newest->ticks) >= 100u)
            push = 1;
    }

    if (push) {
        FM_powerOsd.history[FM_powerOsd.hist_head] = (struct FM_PowerSample){
            .ticks = ticks,
            .rem_mah = (u16)rem_mah,
            .v_mv = (u16)v_mv,
        };
        FM_powerOsd.hist_head = (FM_powerOsd.hist_head + 1u) % POWER_OSD_HISTORY_LEN;
        if (FM_powerOsd.hist_count < POWER_OSD_HISTORY_LEN)
            FM_powerOsd.hist_count++;
    }

    if (FM_powerOsd.hist_count >= 2u) {
        u32 newest_idx = (FM_powerOsd.hist_head + POWER_OSD_HISTORY_LEN - 1u) % POWER_OSD_HISTORY_LEN;
        u32 oldest_idx = (FM_powerOsd.hist_count < POWER_OSD_HISTORY_LEN)
                             ? 0u
                             : FM_powerOsd.hist_head;
        const struct FM_PowerSample *old_s = &FM_powerOsd.history[oldest_idx];
        const struct FM_PowerSample *new_s = &FM_powerOsd.history[newest_idx];
        u32 dt = (u32)(new_s->ticks - old_s->ticks);
        s32 dmah = (s32)old_s->rem_mah - (s32)new_s->rem_mah;
        if (dt >= 200u && dmah != 0) {
            int64_t ma64 = ((int64_t)dmah * 360000ll) / (int64_t)dt;
            if (ma64 > 9999ll) ma64 = 9999ll;
            if (ma64 < -9999ll) ma64 = -9999ll;
            u32 avg_v_mv = ((u32)old_s->v_mv + (u32)new_s->v_mv) >> 1;
            if (avg_v_mv == 0u)
                avg_v_mv = 7400u;
            int64_t mw64 = (ma64 * (int64_t)avg_v_mv) / 1000ll;
            FM_powerOsd.avg_ma = (s32)ma64;
            FM_powerOsd.avg_mw = (s32)mw64;
            FM_powerOsd.power_valid = 1u;
        }
    }
}

void FM_PowerOsd_formatLine1(char *out1)
{
    /* Line 1: "[USB ]5.8W 720mA 87% 1913mAh 8.02V B26C" (<= 39 chars, clear of card/RAW) */
    char *p = out1;
    char *end = out1 + POWER_OSD_LINE_BYTES - 1u;

    if (FM_powerOsd.usb_pwr)
        p = put_str(p, end, "USB ");
    else if (FM_powerOsd.active_slot == 1u)
        p = put_str(p, end, "G1 ");
    else if (FM_powerOsd.active_slot == 2u)
        p = put_str(p, end, "G2 ");

    if (FM_powerOsd.step_valid) {
        p = put_watts(p, end, FM_powerOsd.inst_mw);
        p = put_ch(p, end, ' ');
        s32 ma = FM_powerOsd.inst_ma;
        if (ma < 0) {
            p = put_ch(p, end, '+');
            ma = -ma;
        }
        p = put_uint(p, end, (u32)ma);
        p = put_str(p, end, "mA ");
    } else if (FM_powerOsd.power_valid) {
        p = put_watts(p, end, FM_powerOsd.avg_mw);
        p = put_ch(p, end, ' ');
        s32 ma = FM_powerOsd.avg_ma;
        if (ma < 0) {
            p = put_ch(p, end, '+');
            ma = -ma;
        }
        p = put_uint(p, end, (u32)ma);
        p = put_str(p, end, "mA ");
    } else {
        p = put_str(p, end, "--.-W ---mA ");
    }

    p = put_uint(p, end, FM_powerOsd.pct);
    p = put_str(p, end, "% ");
    p = put_uint(p, end, FM_powerOsd.rem_mah);
    p = put_str(p, end, "mAh ");

    u32 hundredths_v = (FM_powerOsd.v_mv + 5u) / 10u;
    u32 v_whole = hundredths_v / 100u;
    u32 v_frac = hundredths_v % 100u;
    p = put_uint(p, end, v_whole);
    p = put_ch(p, end, '.');
    if (v_frac < 10u)
        p = put_ch(p, end, '0');
    p = put_uint(p, end, v_frac);
    p = put_str(p, end, "V B");
    if (FM_powerOsd.bat_temp_dc < 0) {
        p = put_ch(p, end, '-');
        p = put_uint(p, end, (u32)(-FM_powerOsd.bat_temp_dc) / 10u);
    } else {
        p = put_uint(p, end, (u32)FM_powerOsd.bat_temp_dc / 10u);
    }
    p = put_ch(p, end, 'C');
    *p = '\0';
}

void FM_PowerOsd_formatLine2(char *out2)
{
    /* Line 2 (DETAILED): "dV:-47mV avg:5.8W ~2h39m 1913/2200 C38 S44 N31" */
    char *p = out2;
    char *end = out2 + POWER_OSD_LINE_BYTES - 1u;

    /* Sub-second voltage-sag load readout (suppress 1-LSB < 15 mV noise). */
    p = put_str(p, end, "dV:");
    if (FM_powerOsd.sag_mv >= 15u) {
        p = put_ch(p, end, '-');
        p = put_uint(p, end, FM_powerOsd.sag_mv);
    } else {
        p = put_ch(p, end, '0');
    }
    p = put_str(p, end, "mV avg:");
    if (FM_powerOsd.power_valid)
        p = put_watts(p, end, FM_powerOsd.avg_mw);
    else
        p = put_str(p, end, "--.-W");
    p = put_ch(p, end, ' ');

    if (FM_powerOsd.power_valid && FM_powerOsd.avg_ma > 0) {
        u32 mins = (u32)(((uint64_t)FM_powerOsd.rem_mah * 60ull) / (uint64_t)FM_powerOsd.avg_ma);
        p = put_ch(p, end, '~');
        p = put_duration(p, end, mins);
        p = put_ch(p, end, ' ');
    } else if (FM_powerOsd.power_valid && FM_powerOsd.avg_ma < 0) {
        p = put_str(p, end, "CHG ");
        u32 need = (FM_powerOsd.full_mah > FM_powerOsd.rem_mah)
                       ? (FM_powerOsd.full_mah - FM_powerOsd.rem_mah)
                       : 0u;
        if (need == 0u) {
            p = put_str(p, end, "FULL ");
        } else {
            u32 mins = (u32)(((uint64_t)need * 60ull) / (uint64_t)(-FM_powerOsd.avg_ma));
            p = put_ch(p, end, '~');
            p = put_duration(p, end, mins);
            p = put_ch(p, end, ' ');
        }
    } else if (FM_powerOsd.usb_pwr) {
        p = put_str(p, end, "USB ");
    } else {
        p = put_str(p, end, "~--m ");
    }

    p = put_uint(p, end, FM_powerOsd.rem_mah);
    p = put_ch(p, end, '/');
    p = put_uint(p, end, FM_powerOsd.full_mah);

    p = put_temp_short(p, end, 'C', FM_powerOsd.cpu_temp_dc);
    p = put_temp_short(p, end, 'S', FM_powerOsd.soc_temp_dc);
    p = put_temp_short(p, end, 'N', FM_powerOsd.body_temp_dc);
    p = put_temp_short(p, end, 'M', FM_powerOsd.cfx_temp_dc);
    *p = '\0';
}

/* Called on UI task 1 from FM_FocusTune_idle (4 Hz when POWER OSD != OFF).
 * Reads active battery RemainingCapacity (reg 0x30/70/77) and 10-bit voltage
 * ADC (reg 0x03/04/05) directly via mutexed 0x013d805c for 250 ms latency and
 * exact 1-mAh step timestamps, publishing via a single wait-free atomic word. */
void FM_PowerOsd_poll(u32 ticks)
{
    typedef int (*spi2_read_raw_fn)(u32 reg, u16 *out);
    if (FM_powerOsd.poll_calls > 0u && (u32)(ticks - FM_powerOsd.last_poll_ticks) < 20u)
        return;
    if (*(const volatile u32 *)XH2_UI_MODE_ADDR != XH2_UI_MODE_REC ||
        *(const volatile u32 *)XH2_MENU_ACTIVE_ADDR != 0u)
        return;

    FM_powerOsd.last_poll_ticks = ticks;
    FM_powerOsd.poll_calls++;

    static const u8 rem_regs[3]  = {0x30u, 0x70u, 0x77u};
    static const u8 vadc_regs[3] = {0x03u, 0x04u, 0x05u};
    u32 slot = pick_active_slot();

    spi2_read_raw_fn read_raw = (spi2_read_raw_fn)XH2_FN_SPI2_READ_RAW;
    u16 rem = 0u, vadc = 0u;
    int rc_rem = read_raw(rem_regs[slot], &rem);
    int rc_vadc = read_raw(vadc_regs[slot], &vadc);
    if (rc_rem != 0)
        rem = ((const volatile u16 *)XH2_BATT_REM_MAH_BASE)[slot];
    if (rc_vadc != 0)
        vadc = ((const volatile u16 *)XH2_BATT_VADC_BASE)[slot];

    u64 packed = ((u64)ticks << 32) |
                 (1ull << 28) |
                 ((u64)(slot & 3u) << 26) |
                 ((u64)(vadc & 0x3ffu) << 16) |
                 (u64)rem;
    __atomic_store_n(&powerOsdLivePack, packed, __ATOMIC_RELEASE);
}

static void sample_stock_caches(u32 ticks)
{
    const volatile u16 *vadc_arr = (const volatile u16 *)XH2_BATT_VADC_BASE;
    const volatile u16 *pct_arr = (const volatile u16 *)XH2_BATT_PCT_BASE;
    const volatile u16 *full_arr = (const volatile u16 *)XH2_BATT_FULL_MAH_BASE;
    const volatile u16 *rem_arr = (const volatile u16 *)XH2_BATT_REM_MAH_BASE;
    const u64 temp_addrs[3] = {
        XH2_BATT_TEMP_BODY_DK, XH2_BATT_TEMP_GRIP1_DK, XH2_BATT_TEMP_GRIP2_DK,
    };

    u32 slot = pick_active_slot();
    u32 rem_mah = rem_arr[slot];
    u32 vadc = vadc_arr[slot];
    u32 sample_ticks = ticks;

    /* Prefer fresh 4 Hz SPI2 snapshot from UI task 1 when recent (< 2 s). */
    u64 live = __atomic_load_n(&powerOsdLivePack, __ATOMIC_ACQUIRE);
    if ((live & (1ull << 28)) != 0ull) {
        u32 live_ticks = (u32)(live >> 32);
        u32 live_slot = (u32)((live >> 26) & 3u);
        if (live_slot == slot && (u32)(ticks - live_ticks) < 200u) {
            u32 live_rem = (u32)(live & 0xffffu);
            u32 live_vadc = (u32)((live >> 16) & 0x3ffu);
            if (live_rem > 0u)
                rem_mah = live_rem;
            if (live_vadc > 0u)
                vadc = live_vadc;
            sample_ticks = live_ticks;
        }
    }

    u32 reg40 = *(const volatile u16 *)XH2_BATT_REG40_ADDR;
    u32 reg41 = *(const volatile u16 *)XH2_BATT_REG41_ADDR;
    u32 usb_pwr = (((reg40 >> 7) & 1u) | ((reg41 >> 14) & 1u));

    u32 temp_dk = *(const volatile u16 *)temp_addrs[slot];
    s32 bat_temp_dc = (temp_dk >= 2000u && temp_dk <= 4000u)
                          ? ((s32)temp_dk - 2732)
                          : 0;
    s32 cpu_dc  = (s32)(*(const volatile u16 *)XH2_THERM_CPU_BOARD_DC);
    s32 soc_dc  = (s32)(*(const volatile u16 *)XH2_THERM_SOC_DIE_DC);
    s32 body_dc = (s32)(*(const volatile u16 *)XH2_THERM_BODY_NTC_DC);
    s32 cfx_dc  = (s32)(*(const volatile u16 *)XH2_THERM_CFX_CARD_DC);

    FM_PowerOsd_updateMetrics(sample_ticks, slot, usb_pwr, rem_mah, full_arr[slot],
                              pct_arr[slot], vadc,
                              bat_temp_dc, cpu_dc, soc_dc, body_dc, cfx_dc);
    FM_powerOsd.sample_calls++;
}

void FM_PowerOsd_reset(void)
{
    u32 r = __atomic_load_n(&powerOsdResetSeq, __ATOMIC_RELAXED);
    __atomic_store_n(&powerOsdResetSeq, r + 1u, __ATOMIC_RELEASE);
}

static void apply_draw_reset(void)
{
    u32 r = __atomic_load_n(&powerOsdResetSeq, __ATOMIC_ACQUIRE);
    if (r == powerOsdSeenDrawResetSeq)
        return;
    powerOsdSeenDrawResetSeq = r;
    clear_tracking();
    FM_powerOsd.last_sample_ticks = 0u;
    FM_powerOsd.sample_calls = 0u;
}

/* ---- Native UILIB OpenVG OSD drawing (matches stock 0x054b30c8) --------- */

static void draw_overlay_line(s16 x, s16 y, const char *text, u8 r, u8 g, u8 b)
{
    typedef void (*draw_fn)(const struct uilib_widget *);
    struct uilib_widget lbl = {0};
    lbl.text = text;
    lbl.type = 0x11u;
    lbl.x = x;
    lbl.y = y;
    lbl.max_width = 640;
    lbl.pad_2a = 40u;
    lbl.font_w = 18u;
    lbl.font_h = 18u;
    lbl.line_h = 22u;
    lbl.z_priority = 1u; /* +0x48 = 1: TOP overlay Z-layer (%ip via 0x05081d44) */
    lbl.fg_a = 100u;
    lbl.fg_r = r;
    lbl.fg_g = g;
    lbl.fg_b = b;
    lbl.bg_a = 75u; /* built-in 75% translucent dark strip behind text */
    lbl.bg_r = 0u;
    lbl.bg_g = 0u;
    lbl.bg_b = 0u;
    lbl.ol_a = 100u; /* crisp black outline */
    lbl.ol_r = 0u;
    lbl.ol_g = 0u;
    lbl.ol_b = 0u;
    ((draw_fn)XH2_FN_UILIB_DRAW_WIDGET)(&lbl);
}

/* Draw all swappable detected subjects (white hollow box) and the active AF
 * subject (bright green hollow box, drawn last on top) using Fujifilm's native
 * OpenVG AF-frame primitive 0x050817ac (-> 0x0548f3e0 type 1 -> 0x05490af8) on
 * AF-frame Z-layer 0xd with tag -1 (0xff = exact 1:1 display pixels). */
static void draw_subject_boxes(u32 now)
{
    typedef void (*set_z_fn)(u32 z);
    typedef void (*set_tag_fn)(s32 tag);
    typedef void (*clear_tag_fn)(void);
    typedef void (*draw_box_fn)(u32 mode, s16 x1, s16 y1, s16 x2, s16 y2,
                                s16 arm_w, s16 arm_h, u16 thickness,
                                const u8 *rgb, u8 alpha);
    FM_SubjectBoxSnapshot snap;
    FM_FocusTune_readSubjectBoxes(&snap);
    if (snap.count == 0u || snap.img_w == 0u || snap.img_h == 0u)
        return;
    if ((u32)(now - snap.ticks) > 35u) /* > 350 ms stale -> clear boxes */
        return;

    u32 screen_w = *(const volatile u16 *)XH2_UILIB_SCREEN_W;
    u32 screen_h = *(const volatile u16 *)XH2_UILIB_SCREEN_H;
    if (screen_w < 320u || screen_w > 3840u)
        screen_w = 900u;
    if (screen_h < 240u || screen_h > 2160u)
        screen_h = 600u;

    /* Aspect-fit detector image frame inside active display (LCD 3:2, EVF 4:3, HDMI 16:9). */
    u32 view_x, view_y, view_w, view_h;
    if ((uint64_t)screen_w * (uint64_t)snap.img_h <= (uint64_t)screen_h * (uint64_t)snap.img_w) {
        view_w = screen_w;
        view_h = (u32)(((uint64_t)screen_w * (uint64_t)snap.img_h) / (uint64_t)snap.img_w);
        view_x = 0u;
        view_y = (screen_h - view_h) >> 1;
    } else {
        view_h = screen_h;
        view_w = (u32)(((uint64_t)screen_h * (uint64_t)snap.img_w) / (uint64_t)snap.img_h);
        view_x = (screen_w - view_w) >> 1;
        view_y = 0u;
    }
    if (view_w < 16u || view_h < 16u)
        return;

    static const u8 rgb_white[3] = {255u, 255u, 255u};
    static const u8 rgb_green[3] = {0u, 235u, 65u};
    u16 t_white = (screen_w >= 1200u) ? 5u : 3u;
    u16 t_green = (screen_w >= 1200u) ? 7u : 4u;

    ((set_z_fn)XH2_FN_UILIB_SET_Z)(0xdu);
    ((set_tag_fn)XH2_FN_UILIB_SET_TAG)(-1);
    draw_box_fn draw_box = (draw_box_fn)XH2_FN_UILIB_DRAW_AF_BOX;

    u32 n = snap.count > FM_SUBJECT_BOX_MAX ? FM_SUBJECT_BOX_MAX : snap.count;
    /* Pass 0: inactive swappable candidates (white). Pass 1: active AF subject (green, on top). */
    for (u32 pass = 0u; pass < 2u; ++pass) {
        for (u32 i = 0u; i < n; ++i) {
            const FM_SubjectBox *b = &snap.boxes[i];
            if ((b->active != 0u) != (pass != 0u))
                continue;
            u32 x1 = view_x + (u32)(((uint64_t)b->x1 * (uint64_t)view_w) / 10000ull);
            u32 y1 = view_y + (u32)(((uint64_t)b->y1 * (uint64_t)view_h) / 10000ull);
            u32 x2 = view_x + (u32)(((uint64_t)b->x2 * (uint64_t)view_w) / 10000ull);
            u32 y2 = view_y + (u32)(((uint64_t)b->y2 * (uint64_t)view_h) / 10000ull);
            if (x1 >= screen_w) x1 = screen_w - 1u;
            if (y1 >= screen_h) y1 = screen_h - 1u;
            if (x2 >= screen_w) x2 = screen_w - 1u;
            if (y2 >= screen_h) y2 = screen_h - 1u;
            u16 thick = (pass != 0u) ? t_green : t_white;
            if (x2 <= x1 + (u32)thick * 2u || y2 <= y1 + (u32)thick * 2u)
                continue;
            u32 bw = x2 - x1 + 1u;
            u32 bh = y2 - y1 + 1u;
            /* Seamless full hollow rectangle: four corner arms meeting at edge midpoints. */
            u32 arm_w = (bw + 1u) / 2u;
            u32 arm_h = (bh + 1u) / 2u;
            draw_box(1u, (s16)x1, (s16)y1, (s16)x2, (s16)y2,
                     (s16)arm_w, (s16)arm_h, thick,
                     (pass != 0u) ? rgb_green : rgb_white,
                     (pass != 0u) ? 255u : 230u);
        }
    }
    ((clear_tag_fn)XH2_FN_UILIB_CLEAR_TAG)();
}

void FM_PowerOsd_draw(void)
{
    typedef int (*tick_fn)(u32 *out);
    u32 mode = (u32)FM_FocusTune_currentPowerOsd(0u);
    int boxes_on = FM_FocusTune_currentOption(FM_FOCUS_OPT_SUBJ_BOXES) != 0;
    if (mode == 0u && !boxes_on)
        return;
    if (*(const volatile u8 *)XH2_UILIB_TEXT_READY != 1u)
        return;
    if (*(const volatile u32 *)XH2_UI_MODE_ADDR != XH2_UI_MODE_REC)
        return;
    if (*(const volatile u32 *)XH2_MENU_ACTIVE_ADDR != 0u)
        return;
    if (powerOsdInDraw != 0u)
        return;
    powerOsdInDraw = 1u;

    u32 now = 0u;
    ((tick_fn)XH2_FN_KERNEL_GET_TICK)(&now);

    if (boxes_on)
        draw_subject_boxes(now);

    if (mode != 0u) {
        apply_draw_reset();

        /* Refresh metrics at 4 Hz (250 ms cadence, pure wait-free RAM reads). */
        if (FM_powerOsd.sample_calls == 0u || (u32)(now - FM_powerOsd.last_sample_ticks) >= 25u) {
            FM_powerOsd.last_sample_ticks = now;
            sample_stock_caches(now);
            FM_PowerOsd_formatLine1(FM_powerOsd.line1);
            FM_PowerOsd_formatLine2(FM_powerOsd.line2);
        }

        if (FM_powerOsd.line1[0] != '\0') {
            FM_powerOsd.line1[POWER_OSD_LINE_BYTES - 1u] = '\0';
            draw_overlay_line(80, 14, FM_powerOsd.line1, 255u, 255u, 255u);
        }

        if (mode >= 2u && FM_powerOsd.line2[0] != '\0') {
            FM_powerOsd.line2[POWER_OSD_LINE_BYTES - 1u] = '\0';
            draw_overlay_line(80, 36, FM_powerOsd.line2, 130u, 245u, 255u);
        }
    }

    FM_powerOsd.draw_calls++;
    powerOsdInDraw = 0u;
}

/* Veneer for SITE_UILIB_OVERLAY (0x05091c10: adrp x0, #0x38ea000).
 * Runs stock uilib_draw_overlays (calls 0x05091b64 when [0x038ea090] != 0),
 * then draws our Live-View Power OSD before uilib_flush_frame (0x0508193c). */
__attribute__((naked)) void FM_PowerOsd_overlayVeneer(void)
{
    __asm__ volatile(
        "stp x29, x30, [sp, #-16]!\n"
        "mov x29, sp\n"
        "ldr x0, 1f\n"
        "ldrb w0, [x0]\n"
        "cbz w0, 2f\n"
        "ldr x16, 3f\n"
        "blr x16\n"
        "2:\n"
        "bl  FM_PowerOsd_draw\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n"
        ".balign 8\n"
        "1: .quad 0x038ea090\n"
        "3: .quad 0x05091b64\n"
    );
}

/* ---- Lazy segment-6 hook installation (slot 45 @ 0x03196d40) ------------ */

static int tramp_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == POWER_OSD_LDR_X16 && slot[1] == POWER_OSD_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

void FM_PowerOsd_tryInstall(void)
{
    if (__atomic_load_n(&FM_powerOsd.installed, __ATOMIC_ACQUIRE))
        return;
    if (*(const volatile u8 *)XH2_UILIB_TEXT_READY != 1u)
        return;

    const u64 veneer = (u64)FM_PowerOsd_overlayVeneer;
    volatile u32 *slot = (volatile u32 *)POWER_OSD_TRAMP_ADDR;
    const u64 page = POWER_OSD_TRAMP_ADDR & ~4095ul;

    FM_powerOsd.trampoline.word = 0u;
    FM_powerOsd.trampoline.par = FM_FocusPatch_translate(page);
    if ((FM_powerOsd.trampoline.par & 1ul) ||
        (FM_powerOsd.trampoline.par & 0x0000fffffffff000ul) != page) {
        FM_powerOsd.trampoline.result = 2u; /* NOT_WRITABLE */
        return;
    }

    if (tramp_matches(slot, veneer)) {
        FM_powerOsd.trampoline.word = slot[0];
        FM_powerOsd.trampoline.result = 4u; /* ALREADY_WRITTEN */
    } else {
        for (int i = 0; i < 4; ++i) {
            if (slot[i] != 0u) {
                FM_powerOsd.trampoline.word = slot[i];
                FM_powerOsd.trampoline.result = 3u; /* SLOT_NOT_ZERO */
                return;
            }
        }
        slot[0] = POWER_OSD_LDR_X16;
        slot[1] = POWER_OSD_BR_X16;
        slot[2] = (u32)veneer;
        slot[3] = (u32)(veneer >> 32);
        FM_FocusPatch_syncCode(POWER_OSD_TRAMP_ADDR, POWER_OSD_TRAMP_SIZE);
        FM_powerOsd.trampoline.word = slot[0];
        FM_powerOsd.trampoline.result = tramp_matches(slot, veneer) ? 1u : 5u;
        if (FM_powerOsd.trampoline.result != 1u)
            return;
    }

    const FM_FocusPatchHook hook = {
        SITE_UILIB_OVERLAY,
        POWER_OSD_TRAMP_ADDR,
        OLD_UILIB_OVERLAY,
        0u,
    };
    FM_FocusPatch_apply(&hook, &FM_powerOsd.hook);
    if (FM_powerOsd.hook.result == FM_FOCUS_PATCH_WRITTEN ||
        FM_powerOsd.hook.result == FM_FOCUS_PATCH_ALREADY_WRITTEN) {
        __atomic_store_n(&FM_powerOsd.installed, 1u, __ATOMIC_RELEASE);
    }
}
