/* X-H2 5.30 Cinema Overlays & Movie Shutter Angle (Phase 2, Page 4 of FUJIMOD).
 *
 * Implements five live cinematography & exposure tools using only 2 runtime
 * trampolines (0x03196df0..0x03196e0f) and 0 bytes of graphics-pool DRAM:
 *
 *   1. WAVEFORM (0xd8e):       OFF / LUMA / RGB PARADE
 *      - Bottom-right 192x80 live scope painted onto transparent rear-LCD OSD
 *        pixels (preserving 100% of native HUD/AF boxes). Works in BOTH Stills
 *        and Movie Live View by reading the active movdc picture pool.
 *   2. FALSE COLOR (0xd8f):    OFF / REC.709 / F-LOG2
 *      - 13-zone K7 IRE exposure map + left-edge IRE key bar painted onto
 *        transparent rear-LCD OSD pixels. Works in BOTH Stills and Movie Live
 *        View with 0 bytes of graphics-pool DRAM and suppresses hardware zebras
 *        while active.
 *   3. LOG ZEBRAS (0xd90):     OFF / ON
 *      - Hardware 10-bit LCDC zebra comparator override in display_frame_commit
 *        (0x01439600) translating 50%-100% steps to calibrated F-Log / F-Log2
 *        bounds on rear LCD in Movie mode, restoring stock bounds on exit.
 *   4. FRAMING GUIDE (0xd91):  OFF / 2.39:1 / 1.85:1 / 16:9 / 4:5 VERT / 9:16 VERT
 *      - Crisp 2 px crop border, center crosshair ticks, and 45% dark matte
 *        aligned to the active Stills (3:2) or Movie (16:9) picture area.
 *   5. SHUTTER ANGLE (0xd92):  OFF / 180 / 90 / 144 / 172.8 / 270 / 360 deg
 *      - Retimes Manual Movie shutter speed on UI task 1 whenever FPS or angle
 *        changes in idle Movie standby via the paired stock coarse+fine setters.
 *
 * All addresses, struct offsets, and 32-bit stock instruction words are verified
 * against xh2-530 (SHA-256 be47168cb075ef726e67cb4bb08175a896047a3b0de2bcb6e65333b22cfcb203).
 * Compiled with -mgeneral-regs-only; all menu getters/setters are wait-free.
 */
#include <stdint.h>
#include "xp5_focus.h"
#include "xp5_patch.h"

typedef uint64_t u64;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint16_t u16;
typedef uint8_t  u8;

/* ---- Verified xh2-530 trampoline slots & hook sites --------------------- */
#define CINE_TRAMP_BASE          0x03196df0ul /* 2 x 16 B: 0x03196df0..0x03196e0f */
#define CINE_TRAMP_SIZE          16ul
#define CINE_TRAMP_LDR_X16       0x58000050u
#define CINE_TRAMP_BR_X16        0xd61f0200u

/* Hook 0: sole bl osd_converter_submit (0x014853a0) inside vglib_present_osd */
#define SITE_OSD_CONVERT         0x0147f3a0ul
#define OLD_OSD_CONVERT          0x94001800u /* bl 0x014853a0 */
#define FN_OSD_CONVERTER_SUBMIT  0x014853a0ul

/* Hook 1: ldr w1, [x20, #0x3e8] inside display_frame_commit (0x01436380 + 0x3280) */
#define SITE_LCDC_ZEBRA          0x01439600ul
#define OLD_LCDC_ZEBRA           0xb943ea81u /* ldr w1, [x20, #0x3e8] */
#define RESUME_LCDC_ZEBRA        0x01439604ul

/* ---- Verified xh2-530 rear-LCD OSD & LCDC addresses --------------------- */
#define XH2_LCD_OSD_PIXMAP       0x291ec000ul
#define XH2_LCD_OSD_P0_PRI       0x27bed000ul
#define XH2_LCD_OSD_P0_SEC       0x291ea000ul
#define XH2_LCD_OSD_P1_PRI       0x28342000ul
#define XH2_LCD_OSD_P1_SEC       0x291eb000ul
#define XH2_LCD_WIDTH            900u
#define XH2_LCD_HEIGHT           600u
#define XH2_LCD_PITCH            912u
#define XH2_LCD_ROWS             601u

#define XH2_LCDC_CTX1_BASE       0x0269e3e8ul
#define XH2_LCDC_CTX1_PANEL      0x0269e48cul /* +0xa4 (u32): 0 = rear LCD */
#define XH2_LCDC_CTX1_PROFILE    0x0269e49cul /* +0xb4 (u32): 1=F-Log, 2=F-Log2, 3=F-Log2 C */
#define XH2_LCDC_CTX1_ZEBRA_LOW  0x0269ebcaul /* +0x7e2 (u16): stock 10-bit lower bound */
#define XH2_LCDC_CTX1_SHADOW     0x0269ecd0ul /* +0x8e8: register shadow base */
#define XH2_LCDC_ZEBRA_MODE_OFF  0x3e8u
#define XH2_LCDC_ZEBRA_BND_OFF   0x3f0u
#define XH2_LCDC_PUBLISH_ROUTE   0x0267ebc4ul /* u32: 1 or 4 for rear LCD */

/* ---- Verified xh2-530 live picture pools (Stills + Movie) --------------- */
#define XH2_MOVDC_POOL_SELECTOR  0x04c33db0ul /* u32: 0 = Stills LV, 1 = Movie LV */
#define XH2_MOVDC_STILL_POOL     0x04c37548ul /* 11 rows x 0x68 B */
#define XH2_MOVDC_STILL_ROWS     11u
#define XH2_MOVDC_MOVIE_POOL     0x04c382b0ul /* 7 rows x 0x68 B */
#define XH2_MOVDC_MOVIE_ROWS     7u
#define XH2_MOVDC_ROW_STRIDE     0x68u

/* ---- Verified xh2-530 UI state & Movie Shutter Angle addresses ---------- */
#define XH2_UI_SHOOTING_MODE     0x026802d0ul /* u32: 0x2d = Manual Movie */
#define XH2_UI_SHOOTING_SEL      0x026802d4ul /* u32: 3 = Movie selector */
#define XH2_UI_FRAME_MODE        0x026b8860ul /* u32: 3 = REC, 4 = PLAY */
#define XH2_UI_PENDING_MODE      0x026b886cul /* u32: 0 = idle */
#define XH2_UI_TX_BUSY           0x026b8888ul /* u8: 0 = idle */
#define XH2_MENU_ACTIVE          0x024303d8ul /* u32: 0 = menu closed */
#define XH2_UI_OP_STATUS_BASE    0x03bf4780ul /* u16[231] */
#define XH2_OP_A_REC_SETPARAM    0x1cu
#define XH2_OP_A_SYS_SETPARAM    0x27u
#define XH2_OP_C_REC             0x46u        /* 0x03bf480c: 8 = standby, 33 = recording */

#define XH2_SHUTTER_TABLE        0x01adf110ul /* 84 rows x 4 u32s */
#define XH2_SHUTTER_FIRST_TOKEN  3u
#define XH2_SHUTTER_LAST_TOKEN   75u
#define XH2_MOVIE_FPS_WORKING    0x0268092cul /* u32 */
#define XH2_MOVIE_FPS_SNAPSHOT   0x026c5d6cul /* u32 */
#define XH2_MOVIE_SHUTTER_DEF    0x026c1298ul /* u32: deferred */
#define XH2_MOVIE_SHUTTER_FLICK  0x02680b84ul /* u32: flickerless */

#define XH2_FN_SHUTTER_SET_COARSE   0x01336f88ul /* u32 (u32 tok, u32 mode, u32 sel) */
#define XH2_FN_SHUTTER_TOK_TO_FINE  0x014e55f0ul /* u32 (u32 tok) */
#define XH2_FN_SHUTTER_SET_FINE     0x01336d54ul /* void (u32 fine, u32 mode, u32 sel) */
#define XH2_FN_SHUTTER_TOK_OFFSET   0x01336dfcul /* u32 (void) -> 3 on standard Movie */
#define XH2_FN_SHUTTER_SPECIAL_MODE 0x013374f4ul /* u32 (void) -> 0 on standard Movie */
#define XH2_FN_SETTING_GET_RAW      0x011335ecul /* u32 (u32 id, u32 index) */
#define XH2_FN_VALIDATE_SHUTTER     0x02c86350ul /* u32 (u32 mode, u32 id, u32 value) */
#define XH2_FN_SETTINGS_APPLY       0x0132ffc8ul /* u64 (u64 arg) */
#define XH2_FN_REQUEST_PENDING      0x012e9160ul /* u64 (u32 req): 1 while in flight. 0x012e8814 tests key flags only */
#define XH2_FN_REC_SETPARAM         0x02bbcb18ul /* int (void) */

/* Shifted xh2-530 setting IDs (+1 vs xh2s-730 from 0x79c upward). */
#define XH2_SETP_SHUTTER_VALIDATOR  0x89eu
#define XH2_SETP_SHUTTER_M_MOVIE    0x8a4u
#define XH2_REC_SETPARAM_REQ        (0x20cu << 16)

/* ---- Mode enums --------------------------------------------------------- */
enum {
    CINE_TRAMP_WRITTEN = 1,
    CINE_TRAMP_NOT_WRITABLE,
    CINE_TRAMP_SLOT_NOT_ZERO,
    CINE_TRAMP_ALREADY_WRITTEN,
    CINE_TRAMP_WRITE_FAILED,
};

enum {
    CINE_WAVE_OFF = 0,
    CINE_WAVE_LUMA,
    CINE_WAVE_PARADE,
    CINE_WAVE_COUNT,
};

enum {
    CINE_FC_OFF = 0,
    CINE_FC_REC709,
    CINE_FC_FLOG2,
    CINE_FC_COUNT,
};

enum {
    CINE_ZEBRA_OFF = 0,
    CINE_ZEBRA_ON,
    CINE_ZEBRA_COUNT,
};

enum {
    CINE_GUIDE_OFF = 0,
    CINE_GUIDE_239,
    CINE_GUIDE_185,
    CINE_GUIDE_169,
    CINE_GUIDE_45,
    CINE_GUIDE_916,
    CINE_GUIDE_COUNT,
};

enum {
    CINE_ANGLE_OFF = 0,
    CINE_ANGLE_180,
    CINE_ANGLE_90,
    CINE_ANGLE_144,
    CINE_ANGLE_1728,
    CINE_ANGLE_270,
    CINE_ANGLE_360,
    CINE_ANGLE_COUNT,
};

struct FM_CineOsdRequest {
    u64 source;
    u64 primary;
    u64 secondary;
    u32 width;
    u32 height;
    u64 callback;
};

_Static_assert(sizeof(struct FM_CineOsdRequest) == 0x28u, "OSD request ABI");

struct FM_MovdcPoolRow {
    u64 source;     /* +0x00 */
    u64 reserved08; /* +0x08 */
    u32 state;      /* +0x10 */
    u32 pitch;      /* +0x14: pixels per row (byte stride = pitch * 2) */
    u32 width;      /* +0x18 */
    u32 height;     /* +0x1c */
    u8  pad[0x40];  /* +0x20..+0x5f */
    u64 stamp;      /* +0x60 */
};

_Static_assert(sizeof(struct FM_MovdcPoolRow) == XH2_MOVDC_ROW_STRIDE, "movdc row ABI");

struct FM_CineOverlay {
    u32 installed;           /* +0x00 */
    u32 waveform_mode;       /* +0x04: 0..2 */
    u32 false_color_mode;    /* +0x08: 0..2 */
    u32 log_zebras_mode;     /* +0x0c: 0..1 */
    u32 framing_guide_mode;  /* +0x10: 0..5 */
    u32 shutter_angle_mode;  /* +0x14: 0..6 */
    u32 osd_calls;           /* +0x18 */
    u32 waveform_draws;      /* +0x1c */
    u32 false_color_draws;   /* +0x20 */
    u32 guide_draws;         /* +0x24 */
    u32 zebra_calls;         /* +0x28 */
    u32 zebra_applied;       /* +0x2c */
    u32 zebra_suppressed;    /* +0x30 */
    u32 shutter_retimes;     /* +0x34 */
    u32 shutter_last_token;  /* +0x38 */
    u32 shutter_last_fps;    /* +0x3c */
    u32 pool_tears;          /* +0x40 */
    u32 last_pool_kind;      /* +0x44: 1=still, 2=movie */
    FM_FocusPatchResult hook[2];
    FM_FocusPatchResult trampoline[2];
};

struct FM_CineOverlay FM_cineOverlay;

/* ---- Pixel packing helper (premultiplied ABGR: R<<24 | G<<16 | B<<8 | A) */
static inline u32 pack_abgr(u32 r, u32 g, u32 b, u32 a)
{
    u32 pr = (r * a + 127u) / 255u;
    u32 pg = (g * a + 127u) / 255u;
    u32 pb = (b * a + 127u) / 255u;
    return (pr << 24) | (pg << 16) | (pb << 8) | a;
}

static inline void put_transparent(volatile u32 *px, u32 color)
{
    if ((*px & 0xffu) == 0u)
        *px = color;
}

/* ---- Active live-preview frame lookup (Stills + Movie) ------------------ */
struct FM_LiveFrame {
    const volatile struct FM_MovdcPoolRow *row;
    const volatile u8 *source;
    u32 width;
    u32 height;
    u32 byte_pitch;
    u64 stamp;
    u32 kind; /* 1 = still, 2 = movie */
};

static int find_newest_live_frame(struct FM_LiveFrame *out)
{
    u32 selector = *(const volatile u32 *)XH2_MOVDC_POOL_SELECTOR;
    const volatile struct FM_MovdcPoolRow *pool =
        (selector != 0u) ? (const volatile struct FM_MovdcPoolRow *)XH2_MOVDC_MOVIE_POOL
                         : (const volatile struct FM_MovdcPoolRow *)XH2_MOVDC_STILL_POOL;
    u32 count = (selector != 0u) ? XH2_MOVDC_MOVIE_ROWS : XH2_MOVDC_STILL_ROWS;

    u64 best_stamp = 0ul;
    const volatile struct FM_MovdcPoolRow *best = 0;
    u64 best_src = 0ul;
    u32 best_w = 0u, best_h = 0u, best_pitch = 0u;

    for (u32 i = 0u; i < count; ++i) {
        const volatile struct FM_MovdcPoolRow *r = &pool[i];
        u64 s1 = r->stamp;
        if (s1 == 0ul || s1 <= best_stamp)
            continue;
        u64 src = r->source;
        u32 w = r->width;
        u32 h = r->height;
        u32 p = r->pitch;
        u64 s2 = r->stamp;
        if (s1 != s2)
            continue;
        if (src == 0ul || w < 320u || w > 4096u || h < 180u || h > 4096u || p < w || p > 4096u)
            continue;
        best_stamp = s1;
        best = r;
        best_src = src;
        best_w = w;
        best_h = h;
        best_pitch = p;
    }

    if (!best)
        return 0;

    out->row = best;
    out->source = (const volatile u8 *)(uintptr_t)best_src;
    out->width = best_w;
    out->height = best_h;
    out->byte_pitch = best_pitch * 2u; /* 4:2:2 packed: 2 bytes per pixel */
    out->stamp = best_stamp;
    out->kind = (selector != 0u) ? 2u : 1u;
    return 1;
}

static void compute_viewport(u32 src_w, u32 src_h, u32 *vx0, u32 *vy0, u32 *vw, u32 *vh)
{
    if (src_w == 0u || src_h == 0u) {
        if (*(const volatile u32 *)XH2_UI_SHOOTING_MODE == 0x2du) {
            *vx0 = 0u;
            *vy0 = 47u;
            *vw = 900u;
            *vh = 506u;
        } else {
            *vx0 = 0u;
            *vy0 = 0u;
            *vw = 900u;
            *vh = 600u;
        }
        return;
    }

    if (src_w * XH2_LCD_HEIGHT >= src_h * XH2_LCD_WIDTH) {
        u32 h = (XH2_LCD_WIDTH * src_h + (src_w / 2u)) / src_w;
        if (h > XH2_LCD_HEIGHT)
            h = XH2_LCD_HEIGHT;
        *vx0 = 0u;
        *vy0 = (XH2_LCD_HEIGHT - h) / 2u;
        *vw = XH2_LCD_WIDTH;
        *vh = h;
    } else {
        u32 w = (XH2_LCD_HEIGHT * src_w + (src_h / 2u)) / src_h;
        if (w > XH2_LCD_WIDTH)
            w = XH2_LCD_WIDTH;
        *vx0 = (XH2_LCD_WIDTH - w) / 2u;
        *vy0 = 0u;
        *vw = w;
        *vh = XH2_LCD_HEIGHT;
    }
}

/* ---- 1. Waveform (LUMA + RGB PARADE, 192 x 64 scope) -------------------- */
#define WAVE_COLS      192u
#define WAVE_LEVELS    64u
#define WAVE_X0        684u
#define WAVE_Y0        450u
#define WAVE_ROWS      32u
#define WAVE_PEAK      7u

static u8 waveBins[2][WAVE_LEVELS][WAVE_COLS / 2u];
static u8 waveActiveBuf;
static u8 waveCanReuse;
static u8 waveLastMode;

static inline u32 clamp255(s32 v)
{
    if (v < 0)
        return 0u;
    if (v > 255)
        return 255u;
    return (u32)v;
}

static inline void bump_bin(u8 bins[WAVE_LEVELS][WAVE_COLS / 2u], u32 col, u32 val255)
{
    u32 y = (WAVE_LEVELS - 1u) - (val255 >> 2);
    u32 shift = (col & 1u) * 4u;
    u8 *pair = &bins[y][col >> 1];
    u32 cur = (*pair >> shift) & 15u;
    if (cur < WAVE_PEAK)
        *pair = (u8)(*pair + (1u << shift));
}

static void render_waveform(volatile u32 *osd, u32 mode, const struct FM_LiveFrame *frame, int has_frame)
{
    u32 bg = pack_abgr(7u, 5u, 3u, 175u);
    u32 gr = pack_abgr(88u, 81u, 66u, 195u);
    u32 div = pack_abgr(120u, 114u, 102u, 200u);

    if (waveLastMode != (u8)mode) {
        waveCanReuse = 0u;
        waveLastMode = (u8)mode;
    }

    int verified = 0;
    u32 next_buf = (u32)(waveActiveBuf ^ 1u);
    if (has_frame) {
        for (u32 y = 0u; y < WAVE_LEVELS; ++y)
            for (u32 x = 0u; x < WAVE_COLS / 2u; ++x)
                waveBins[next_buf][y][x] = 0u;

        u32 row_step = frame->height / WAVE_ROWS;
        if (row_step < 1u)
            row_step = 1u;

        if (mode == CINE_WAVE_LUMA) {
            for (u32 r = 0u; r < WAVE_ROWS; ++r) {
                u32 sy = r * row_step + (row_step >> 1);
                if (sy >= frame->height)
                    sy = frame->height - 1u;
                const volatile u8 *line = frame->source + (u64)sy * (u64)frame->byte_pitch;
                for (u32 c = 0u; c < WAVE_COLS; ++c) {
                    u32 sx = (c * frame->width) / WAVE_COLS;
                    /* 4:2:2 packed layout: [Y0, Y1, Cb, Cr] per 2 pixels (4 bytes). */
                    u32 quad = (sx >> 1) * 4u;
                    u32 luma = line[quad + (sx & 1u)];
                    bump_bin(waveBins[next_buf], c, luma);
                }
            }
        } else {
            /* RGB PARADE: 3 panels of 64 columns (R: 0..63, G: 64..127, B: 128..191). */
            for (u32 r = 0u; r < WAVE_ROWS; ++r) {
                u32 sy = r * row_step + (row_step >> 1);
                if (sy >= frame->height)
                    sy = frame->height - 1u;
                const volatile u8 *line = frame->source + (u64)sy * (u64)frame->byte_pitch;
                for (u32 c = 0u; c < 64u; ++c) {
                    u32 sx = (c * frame->width) / 64u;
                    u32 quad = (sx >> 1) * 4u;
                    s32 yv = (s32)line[quad + (sx & 1u)];
                    s32 cb = (s32)line[quad + 2u] - 128;
                    s32 cr = (s32)line[quad + 3u] - 128;
                    u32 rv = clamp255(yv + ((359 * cr) >> 8));
                    u32 gv = clamp255(yv - ((88 * cb + 183 * cr) >> 8));
                    u32 bv = clamp255(yv + ((454 * cb) >> 8));
                    bump_bin(waveBins[next_buf], c, rv);
                    bump_bin(waveBins[next_buf], 64u + c, gv);
                    bump_bin(waveBins[next_buf], 128u + c, bv);
                }
            }
        }

        if (frame->row->stamp == frame->stamp) {
            waveActiveBuf = (u8)next_buf;
            verified = 1;
        } else {
            FM_cineOverlay.pool_tears++;
        }
    }

    if (!verified && !waveCanReuse)
        return;
    waveCanReuse = (u8)verified;

    const u8 (*bins)[WAVE_COLS / 2u] = waveBins[waveActiveBuf];
    u32 tr_luma = pack_abgr(165u, 203u, 88u, 226u);
    u32 pk_luma = pack_abgr(227u, 255u, 178u, 255u);
    u32 tr_r = pack_abgr(232u, 72u, 64u, 230u);
    u32 pk_r = pack_abgr(255u, 180u, 168u, 255u);
    u32 tr_g = pack_abgr(84u, 220u, 96u, 230u);
    u32 pk_g = pack_abgr(196u, 255u, 196u, 255u);
    u32 tr_b = pack_abgr(76u, 148u, 248u, 230u);
    u32 pk_b = pack_abgr(188u, 220u, 255u, 255u);

    for (u32 y = 0u; y < WAVE_LEVELS; ++y) {
        int is_grid = (y == 0u || y == (WAVE_LEVELS - 1u) || y == 31u);
        volatile u32 *dst = osd + (WAVE_Y0 + y) * XH2_LCD_PITCH + WAVE_X0;
        for (u32 x = 0u; x < WAVE_COLS; ++x) {
            if ((dst[x] & 0xffu) != 0u)
                continue;
            u32 cnt = (bins[y][x >> 1] >> ((x & 1u) * 4u)) & 15u;
            u32 color;
            if (cnt != 0u) {
                if (mode == CINE_WAVE_LUMA) {
                    color = (cnt >= WAVE_PEAK) ? pk_luma : tr_luma;
                } else if (x < 64u) {
                    color = (cnt >= WAVE_PEAK) ? pk_r : tr_r;
                } else if (x < 128u) {
                    color = (cnt >= WAVE_PEAK) ? pk_g : tr_g;
                } else {
                    color = (cnt >= WAVE_PEAK) ? pk_b : tr_b;
                }
            } else if (mode == CINE_WAVE_PARADE && (x == 64u || x == 128u)) {
                color = div;
            } else {
                color = is_grid ? gr : bg;
            }
            dst[x] = color;
        }
    }
    FM_cineOverlay.waveform_draws++;
}

/* ---- 2. Framing Guides (Stills + Movie, transparent OSD pixels) --------- */
static void render_framing_guide(volatile u32 *osd, u32 mode, u32 vx0, u32 vy0, u32 vw, u32 vh)
{
    static const struct { u16 num; u16 den; } ratios[CINE_GUIDE_COUNT] = {
        {0u, 1u},
        {239u, 100u}, /* 2.39:1 */
        {185u, 100u}, /* 1.85:1 */
        {16u, 9u},    /* 16:9 */
        {4u, 5u},     /* 4:5 VERT */
        {9u, 16u},    /* 9:16 VERT */
    };
    if (mode == CINE_GUIDE_OFF || mode >= CINE_GUIDE_COUNT)
        return;

    u32 num = ratios[mode].num;
    u32 den = ratios[mode].den;
    u32 gw, gh;
    if (vw * den >= vh * num) {
        gh = vh;
        gw = (vh * num + (den / 2u)) / den;
    } else {
        gw = vw;
        gh = (vw * den + (num / 2u)) / num;
    }
    if (gw < 8u || gh < 8u)
        return;

    u32 gx0 = vx0 + (vw - gw) / 2u;
    u32 gy0 = vy0 + (vh - gh) / 2u;
    u32 gx1 = gx0 + gw;
    u32 gy1 = gy0 + gh;
    u32 vx1 = vx0 + vw;
    u32 vy1 = vy0 + vh;

    u32 matte = pack_abgr(0u, 0u, 0u, 115u);
    u32 line  = pack_abgr(255u, 255u, 255u, 224u);

    /* Dark matte outside crop rectangle within the active picture viewport. */
    for (u32 y = vy0; y < vy1; ++y) {
        volatile u32 *row = osd + y * XH2_LCD_PITCH;
        if (y < gy0 || y >= gy1) {
            for (u32 x = vx0; x < vx1; ++x)
                put_transparent(&row[x], matte);
        } else {
            for (u32 x = vx0; x < gx0; ++x)
                put_transparent(&row[x], matte);
            for (u32 x = gx1; x < vx1; ++x)
                put_transparent(&row[x], matte);
        }
    }

    /* Crisp 2 px white border around the crop rectangle. */
    for (u32 t = 0u; t < 2u; ++t) {
        u32 yt = gy0 + t;
        u32 yb = gy1 - 1u - t;
        volatile u32 *rt = osd + yt * XH2_LCD_PITCH;
        volatile u32 *rb = osd + yb * XH2_LCD_PITCH;
        for (u32 x = gx0; x < gx1; ++x) {
            put_transparent(&rt[x], line);
            put_transparent(&rb[x], line);
        }
        u32 xl = gx0 + t;
        u32 xr = gx1 - 1u - t;
        for (u32 y = gy0; y < gy1; ++y) {
            put_transparent(&osd[y * XH2_LCD_PITCH + xl], line);
            put_transparent(&osd[y * XH2_LCD_PITCH + xr], line);
        }
    }

    /* Subtle 12 px center crosshair ticks. */
    u32 cx = (gx0 + gx1) / 2u;
    u32 cy = (gy0 + gy1) / 2u;
    for (u32 d = 0u; d <= 6u; ++d) {
        put_transparent(&osd[cy * XH2_LCD_PITCH + cx - d], line);
        put_transparent(&osd[cy * XH2_LCD_PITCH + cx + d], line);
        put_transparent(&osd[(cy - d) * XH2_LCD_PITCH + cx], line);
        put_transparent(&osd[(cy + d) * XH2_LCD_PITCH + cx], line);
    }

    FM_cineOverlay.guide_draws++;
}

/* ---- 3. False Color (13-zone K7 IRE chart, REC.709 & F-LOG2) ------------ */
/* Exact K7 exposure chart swatches converted to premultiplied ABGR (alpha 0xff). */
static const u32 k7Swatches[13] = {
    0x402246ffu, /*  0: Purple       (crushed blacks / <2 IRE) */
    0x2b5680ffu, /*  1: Deep Blue    (shadows) */
    0x34778affu, /*  2: Cyan-Blue */
    0x4c9792ffu, /*  3: Teal */
    0x727272ffu, /*  4: Dark Gray */
    0x61b63fffu, /*  5: Green        (18% middle gray) */
    0x8a8a8affu, /*  6: Mid Gray */
    0xd36065ffu, /*  7: Pink         (skin tones) */
    0xbbbbbbffu, /*  8: Light Gray */
    0xd8d97cffu, /*  9: Light Yellow */
    0xe7fa22ffu, /* 10: Bright Yellow */
    0xd97225ffu, /* 11: Orange       (near clip) */
    0xd00022ffu, /* 12: Red          (clipped) */
};

/* First 8-bit luma code of each brighter band (bands 1..12). */
static const u8 k7Rec709Thresh[12] = {
    20u, 31u, 44u, 60u, 99u, 108u, 130u, 143u, 187u, 200u, 222u, 231u,
};

/* Calibrated F-Log2 to Rec.709 neutral-axis band thresholds (xh2s/xh2 XP5). */
static const u8 k7Flog2Thresh[12] = {
    33u, 50u, 63u, 78u, 103u, 108u, 116u, 122u, 152u, 167u, 192u, 224u,
};

static u32 fcLut[256];
static u32 fcLutMode;

static void ensure_fc_lut(u32 mode)
{
    if (fcLutMode == mode)
        return;
    const u8 *th = (mode == CINE_FC_FLOG2) ? k7Flog2Thresh : k7Rec709Thresh;
    u32 band = 0u;
    for (u32 y = 0u; y < 256u; ++y) {
        while (band < 12u && y >= th[band])
            band++;
        fcLut[y] = k7Swatches[band];
    }
    fcLutMode = mode;
}

static void render_false_color(volatile u32 *osd, u32 mode, const struct FM_LiveFrame *frame,
                               u32 vx0, u32 vy0, u32 vw, u32 vh)
{
    ensure_fc_lut(mode);

    /* Left-edge vertical IRE key bar (x=6..15, 13 bands x 24 px from top red to bottom purple). */
    const u32 bar_x = 6u;
    const u32 bar_y = 144u;
    const u32 band_h = 24u;
    for (u32 b = 0u; b < 13u; ++b) {
        u32 color = k7Swatches[12u - b];
        u32 y0 = bar_y + b * band_h;
        for (u32 y = y0; y < y0 + band_h; ++y) {
            volatile u32 *row = osd + y * XH2_LCD_PITCH + bar_x;
            for (u32 x = 0u; x < 10u; ++x)
                put_transparent(&row[x], color);
        }
    }

    /* Precompute source-X byte offsets for each 2-px horizontal block (max 450 blocks). */
    u32 blocks_x = vw >> 1;
    if (blocks_x > (XH2_LCD_WIDTH >> 1))
        blocks_x = (XH2_LCD_WIDTH >> 1);
    u32 blocks_y = vh >> 1;
    if (blocks_y > (XH2_LCD_HEIGHT >> 1))
        blocks_y = (XH2_LCD_HEIGHT >> 1);

    u16 x_off[XH2_LCD_WIDTH / 2u];
    for (u32 bx = 0u; bx < blocks_x; ++bx) {
        u32 sx = ((bx * 2u + 1u) * frame->width) / vw;
        if (sx >= frame->width)
            sx = frame->width - 1u;
        x_off[bx] = (u16)(((sx >> 1) * 4u) + (sx & 1u));
    }

    for (u32 by = 0u; by < blocks_y; ++by) {
        u32 sy = ((by * 2u + 1u) * frame->height) / vh;
        if (sy >= frame->height)
            sy = frame->height - 1u;
        const volatile u8 *src_line = frame->source + (u64)sy * (u64)frame->byte_pitch;
        volatile u32 *r0 = osd + (vy0 + by * 2u) * XH2_LCD_PITCH + vx0;
        volatile u32 *r1 = r0 + XH2_LCD_PITCH;
        for (u32 bx = 0u; bx < blocks_x; ++bx) {
            u32 color = fcLut[src_line[x_off[bx]]];
            u32 dx = bx * 2u;
            put_transparent(&r0[dx], color);
            put_transparent(&r0[dx + 1u], color);
            put_transparent(&r1[dx], color);
            put_transparent(&r1[dx + 1u], color);
        }
    }

    if (frame->row->stamp != frame->stamp)
        FM_cineOverlay.pool_tears++;
    FM_cineOverlay.false_color_draws++;
}

/* ---- Hook 0: OSD converter submission (0x0147f3a0) ---------------------- */
static int is_rear_lcd_osd_request(const struct FM_CineOsdRequest *req)
{
    if (!req ||
        req->source != XH2_LCD_OSD_PIXMAP ||
        req->width != XH2_LCD_PITCH ||
        req->height != XH2_LCD_ROWS)
        return 0;
    return (req->primary == XH2_LCD_OSD_P0_PRI && req->secondary == XH2_LCD_OSD_P0_SEC) ||
           (req->primary == XH2_LCD_OSD_P1_PRI && req->secondary == XH2_LCD_OSD_P1_SEC);
}

int FM_cineOsdSubmitVeneer(const struct FM_CineOsdRequest *req)
{
    typedef int (*osd_submit_fn)(const struct FM_CineOsdRequest *);
    FM_cineOverlay.osd_calls++;

    u32 wmode = __atomic_load_n(&FM_cineOverlay.waveform_mode, __ATOMIC_ACQUIRE);
    u32 fmode = __atomic_load_n(&FM_cineOverlay.false_color_mode, __ATOMIC_ACQUIRE);
    u32 gmode = __atomic_load_n(&FM_cineOverlay.framing_guide_mode, __ATOMIC_ACQUIRE);

    if ((wmode | fmode | gmode) != 0u &&
        is_rear_lcd_osd_request(req) &&
        *(const volatile u32 *)XH2_UI_FRAME_MODE == 3u &&
        *(const volatile u32 *)XH2_MENU_ACTIVE == 0u &&
        *(const volatile u32 *)XH2_LCDC_CTX1_PANEL == 0u) {

        struct FM_LiveFrame frame;
        int has_frame = find_newest_live_frame(&frame);
        if (has_frame)
            FM_cineOverlay.last_pool_kind = frame.kind;

        u32 vx0, vy0, vw, vh;
        compute_viewport(has_frame ? frame.width : 0u, has_frame ? frame.height : 0u,
                         &vx0, &vy0, &vw, &vh);

        volatile u32 *osd = (volatile u32 *)(uintptr_t)req->source;

        /* Paint priority on transparent OSD pixels: Waveform -> Guides -> False Color. */
        if (wmode != CINE_WAVE_OFF)
            render_waveform(osd, wmode, &frame, has_frame);
        if (gmode != CINE_GUIDE_OFF)
            render_framing_guide(osd, gmode, vx0, vy0, vw, vh);
        if (fmode != CINE_FC_OFF && has_frame)
            render_false_color(osd, fmode, &frame, vx0, vy0, vw, vh);
    }

    return ((osd_submit_fn)FN_OSD_CONVERTER_SUBMIT)(req);
}

/* ---- 4. Hardware LCDC Log Zebras (Hook 1: 0x01439600) ------------------- */
static const struct {
    u16 flog;
    u16 flog2;
} zebraLogBounds[11] = {
    {768u,  692u}, /* 50% */
    {800u,  716u}, /* 55% */
    {832u,  736u}, /* 60% */
    {864u,  760u}, /* 65% */
    {888u,  780u}, /* 70% */
    {912u,  796u}, /* 75% */
    {936u,  812u}, /* 80% */
    {960u,  828u}, /* 85% */
    {984u,  844u}, /* 90% */
    {1000u, 860u}, /* 95% */
    {1016u, 868u}, /* 100% */
};

static u32 zebraLastLowPlusOne;

static void restore_stock_zebra_low(volatile u8 *shadow)
{
    if (zebraLastLowPlusOne != 0u) {
        volatile u32 *bounds_reg = (volatile u32 *)(shadow + XH2_LCDC_ZEBRA_BND_OFF);
        u32 packed = *bounds_reg;
        if ((packed & 0x3ffu) + 1u == zebraLastLowPlusOne) {
            u32 stock_low = *(const volatile u16 *)XH2_LCDC_CTX1_ZEBRA_LOW;
            *bounds_reg = (packed & ~0x3ffu) | (stock_low & 0x3ffu);
        }
        zebraLastLowPlusOne = 0u;
    }
}

u32 FM_cineLcdcZebraPublish(volatile u8 *shadow)
{
    FM_cineOverlay.zebra_calls++;
    u32 mode = *(const volatile u32 *)(shadow + XH2_LCDC_ZEBRA_MODE_OFF);
    u16 crec = ((const volatile u16 *)XH2_UI_OP_STATUS_BASE)[XH2_OP_C_REC];

    if (crec != 8u && crec != 33u) {
        restore_stock_zebra_low(shadow);
        return mode;
    }

    if (__atomic_load_n(&FM_cineOverlay.false_color_mode, __ATOMIC_ACQUIRE) != CINE_FC_OFF) {
        restore_stock_zebra_low(shadow);
        FM_cineOverlay.zebra_suppressed++;
        return mode & ~3u;
    }

    if (__atomic_load_n(&FM_cineOverlay.log_zebras_mode, __ATOMIC_ACQUIRE) != CINE_ZEBRA_OFF &&
        *(const volatile u32 *)XH2_LCDC_CTX1_PANEL == 0u &&
        *(const volatile u32 *)XH2_UI_SHOOTING_MODE == 0x2du &&
        (mode & 3u) != 0u) {
        u32 route = *(const volatile u32 *)XH2_LCDC_PUBLISH_ROUTE;
        if (route == 1u || route == 4u) {
            u32 profile = *(const volatile u32 *)XH2_LCDC_CTX1_PROFILE;
            if (profile >= 1u && profile <= 3u) {
                u16 stock = *(const volatile u16 *)XH2_LCDC_CTX1_ZEBRA_LOW;
                for (u32 i = 0u; i < 11u; ++i) {
                    u16 stock_level = (u16)(4u * ((2540u + 255u * i) / 20u));
                    if (stock_level == stock) {
                        u32 low = (profile == 1u) ? zebraLogBounds[i].flog : zebraLogBounds[i].flog2;
                        volatile u32 *bounds_reg = (volatile u32 *)(shadow + XH2_LCDC_ZEBRA_BND_OFF);
                        *bounds_reg = (*bounds_reg & ~0x3ffu) | low;
                        zebraLastLowPlusOne = low + 1u;
                        FM_cineOverlay.zebra_applied++;
                        return mode;
                    }
                }
            }
        }
    }

    restore_stock_zebra_low(shadow);
    return mode;
}

__attribute__((naked)) void FM_cineLcdcZebraHook(void)
{
    __asm__ volatile(
        "ldr  x1, 2f\n"
        "eor  x1, x1, x20\n"
        "cbnz x1, 1f\n"
        "stp  x0, x30, [sp, #-160]!\n"
        "stp  x2, x3, [sp, #16]\n"
        "stp  x4, x5, [sp, #32]\n"
        "stp  x6, x7, [sp, #48]\n"
        "stp  x8, x9, [sp, #64]\n"
        "stp  x10, x11, [sp, #80]\n"
        "stp  x12, x13, [sp, #96]\n"
        "stp  x14, x15, [sp, #112]\n"
        "stp  x16, x17, [sp, #128]\n"
        "mrs  x1, nzcv\n"
        "str  x1, [sp, #144]\n"
        "mov  x0, x20\n"
        "bl   FM_cineLcdcZebraPublish\n"
        "ldr  x1, [sp, #144]\n"
        "msr  nzcv, x1\n"
        "mov  w1, w0\n"
        "ldp  x16, x17, [sp, #128]\n"
        "ldp  x14, x15, [sp, #112]\n"
        "ldp  x12, x13, [sp, #96]\n"
        "ldp  x10, x11, [sp, #80]\n"
        "ldp  x8, x9, [sp, #64]\n"
        "ldp  x6, x7, [sp, #48]\n"
        "ldp  x4, x5, [sp, #32]\n"
        "ldp  x2, x3, [sp, #16]\n"
        "ldp  x0, x30, [sp], #160\n"
        "ldr  x16, 3f\n"
        "br   x16\n"
        "1:\n"
        "ldr  w1, [x20, #0x3e8]\n"
        "ldr  x16, 3f\n"
        "br   x16\n"
        ".balign 8\n"
        "2: .quad 0x0269ecd0\n"
        "3: .quad 0x01439604\n"
    );
}

/* ---- 5. Movie Shutter Angle (UI task 1 idle retime) --------------------- */
static const u16 shutterAngleTenths[CINE_ANGLE_COUNT] = {
    0u,    /* OFF */
    1800u, /* 180.0 deg */
    900u,  /* 90.0 deg */
    1440u, /* 144.0 deg */
    1728u, /* 172.8 deg */
    2700u, /* 270.0 deg */
    3600u, /* 360.0 deg */
};

static u32 shutterLastAppliedMode;
static u32 shutterLastAppliedFps;

static u32 nominal_movie_fps(u32 fps_code)
{
    switch (fps_code) {
    case 1u:
    case 2u: return 24u;
    case 3u: return 25u;
    case 4u: return 30u;
    case 5u: return 50u;
    case 6u: return 60u;
    case 7u: return 100u;
    case 8u: return 120u;
    case 9u: return 200u;
    case 10u: return 240u;
    default: return 0u;
    }
}

static u32 find_shutter_token(u32 fps, u32 angle_tenths)
{
    typedef u32 (*validate_fn)(u32, u32, u32);
    const volatile u32 (*table)[4] = (const volatile u32 (*)[4])XH2_SHUTTER_TABLE;
    validate_fn validate = (validate_fn)(uintptr_t)XH2_FN_VALIDATE_SHUTTER;

    const u64 desired = 360000ull * (u64)fps;
    u32 best_tok = 0u;
    u32 best_spd = 0u;
    u64 best_err = 0ull;
    u32 first_spd = 0u;
    u32 last_spd = 0u;

    for (u32 tok = XH2_SHUTTER_FIRST_TOKEN; tok <= XH2_SHUTTER_LAST_TOKEN; ++tok) {
        u32 spd = table[tok][0];
        u32 norm = table[tok][1];
        if (spd < 100u || spd > 1000000u || norm == 0xffffffffu)
            continue;
        if (validate(0x2du, XH2_SETP_SHUTTER_VALIDATOR, tok) != 1u)
            continue;
        if (first_spd == 0u)
            first_spd = spd;
        last_spd = spd;

        u64 actual = (u64)angle_tenths * (u64)spd;
        u64 err = (actual < desired) ? (desired - actual) : (actual - desired);
        if (best_tok == 0u || err * (u64)best_spd <= best_err * (u64)spd) {
            best_tok = tok;
            best_spd = spd;
            best_err = err;
        }
    }

    if (best_tok == 0u ||
        (u64)angle_tenths * (u64)first_spd > desired ||
        (u64)angle_tenths * (u64)last_spd < desired)
        return 0u;
    return best_tok;
}

void FM_CineOverlay_idle(u32 ticks)
{
    (void)ticks;
    u32 mode = __atomic_load_n(&FM_cineOverlay.shutter_angle_mode, __ATOMIC_ACQUIRE);
    if (mode == CINE_ANGLE_OFF || mode >= CINE_ANGLE_COUNT) {
        if (shutterLastAppliedMode != 0u) {
            shutterLastAppliedMode = 0u;
            shutterLastAppliedFps = 0u;
        }
        return;
    }

    /* Strictly guard: Manual Movie REC standby, no active menu/transaction/flickerless. */
    if (*(const volatile u32 *)XH2_UI_SHOOTING_MODE != 0x2du ||
        *(const volatile u32 *)XH2_UI_SHOOTING_SEL != 3u ||
        *(const volatile u32 *)XH2_UI_FRAME_MODE != 3u ||
        *(const volatile u32 *)XH2_UI_PENDING_MODE != 0u ||
        *(const volatile u8 *)XH2_UI_TX_BUSY != 0u ||
        *(const volatile u32 *)XH2_MENU_ACTIVE != 0u ||
        *(const volatile u32 *)XH2_MOVIE_SHUTTER_DEF != 0u ||
        *(const volatile u32 *)XH2_MOVIE_SHUTTER_FLICK != 0u)
        return;

    const volatile u16 *ops = (const volatile u16 *)XH2_UI_OP_STATUS_BASE;
    if (ops[XH2_OP_A_REC_SETPARAM] != 0u ||
        ops[XH2_OP_A_SYS_SETPARAM] != 0u ||
        ops[XH2_OP_C_REC] != 8u)
        return;

    u32 fps_work = *(const volatile u32 *)XH2_MOVIE_FPS_WORKING;
    u32 fps_snap = *(const volatile u32 *)XH2_MOVIE_FPS_SNAPSHOT;
    if (fps_work == 0u || fps_work != fps_snap)
        return;

    u32 fps = nominal_movie_fps(fps_work);
    if (fps == 0u)
        return;

    if (mode == shutterLastAppliedMode && fps == shutterLastAppliedFps)
        return;

    typedef u32 (*u32_void_fn)(void);
    typedef u32 (*get_raw_fn)(u32, u32);
    typedef u32 (*set_coarse_fn)(u32, u32, u32);
    typedef u32 (*tok_to_fine_fn)(u32);
    typedef void (*set_fine_fn)(u32, u32, u32);
    typedef u64 (*apply_fn)(u64);
    typedef u64 (*pending_fn)(u32);
    typedef int (*rec_setparam_fn)(void);

    if (((u32_void_fn)(uintptr_t)XH2_FN_SHUTTER_SPECIAL_MODE)() != 0u ||
        ((u32_void_fn)(uintptr_t)XH2_FN_SHUTTER_TOK_OFFSET)() != 3u)
        return;

    u32 target = find_shutter_token(fps, shutterAngleTenths[mode]);
    if (target < XH2_SHUTTER_FIRST_TOKEN || target > XH2_SHUTTER_LAST_TOKEN)
        return;

    u32 cur_tok = ((get_raw_fn)(uintptr_t)XH2_FN_SETTING_GET_RAW)(XH2_SETP_SHUTTER_M_MOVIE, 0u) + 2u;
    if (target != cur_tok) {
        if (((pending_fn)(uintptr_t)XH2_FN_REQUEST_PENDING)(XH2_REC_SETPARAM_REQ) != 0u)
            return; /* nothing changed yet: the next poll tries again */
        u32 fine = ((tok_to_fine_fn)(uintptr_t)XH2_FN_SHUTTER_TOK_TO_FINE)(target);
        (void)((set_coarse_fn)(uintptr_t)XH2_FN_SHUTTER_SET_COARSE)(target, 0x2du, 3u);
        ((set_fine_fn)(uintptr_t)XH2_FN_SHUTTER_SET_FINE)(fine, 0x2du, 3u);
        (void)((apply_fn)(uintptr_t)XH2_FN_SETTINGS_APPLY)(0ul);
        (void)((rec_setparam_fn)(uintptr_t)XH2_FN_REC_SETPARAM)();
        FM_cineOverlay.shutter_retimes++;
    }

    shutterLastAppliedMode = mode;
    shutterLastAppliedFps = fps;
    FM_cineOverlay.shutter_last_token = target;
    FM_cineOverlay.shutter_last_fps = fps;
}

/* ---- Wait-free public menu getters / setters ---------------------------- */
int FM_CineOverlay_currentWaveform(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_cineOverlay.waveform_mode, __ATOMIC_RELAXED);
}

int FM_CineOverlay_applyWaveform(u32 context, u32 mode)
{
    (void)context;
    if (mode >= CINE_WAVE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_cineOverlay.waveform_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_cineOverlay.waveform_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

int FM_CineOverlay_currentFalseColor(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_cineOverlay.false_color_mode, __ATOMIC_RELAXED);
}

int FM_CineOverlay_applyFalseColor(u32 context, u32 mode)
{
    (void)context;
    if (mode >= CINE_FC_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_cineOverlay.false_color_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_cineOverlay.false_color_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

int FM_CineOverlay_currentLogZebras(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_cineOverlay.log_zebras_mode, __ATOMIC_RELAXED);
}

int FM_CineOverlay_applyLogZebras(u32 context, u32 mode)
{
    (void)context;
    if (mode >= CINE_ZEBRA_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_cineOverlay.log_zebras_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_cineOverlay.log_zebras_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

int FM_CineOverlay_currentFramingGuide(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_cineOverlay.framing_guide_mode, __ATOMIC_RELAXED);
}

int FM_CineOverlay_applyFramingGuide(u32 context, u32 mode)
{
    (void)context;
    if (mode >= CINE_GUIDE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_cineOverlay.framing_guide_mode, __ATOMIC_RELAXED);
    __atomic_store_n(&FM_cineOverlay.framing_guide_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

int FM_CineOverlay_currentShutterAngle(u32 context)
{
    (void)context;
    return (int)__atomic_load_n(&FM_cineOverlay.shutter_angle_mode, __ATOMIC_RELAXED);
}

int FM_CineOverlay_applyShutterAngle(u32 context, u32 mode)
{
    (void)context;
    if (mode >= CINE_ANGLE_COUNT)
        return 0;
    u32 prev = __atomic_load_n(&FM_cineOverlay.shutter_angle_mode, __ATOMIC_RELAXED);
    if (prev != mode) {
        shutterLastAppliedMode = 0u;
        shutterLastAppliedFps = 0u;
    }
    __atomic_store_n(&FM_cineOverlay.shutter_angle_mode, mode, __ATOMIC_RELEASE);
    return prev != mode;
}

/* ---- Trampoline + Hook Installer ---------------------------------------- */
static int trampoline_matches(const volatile u32 *slot, u64 veneer)
{
    return slot[0] == CINE_TRAMP_LDR_X16 && slot[1] == CINE_TRAMP_BR_X16 &&
           slot[2] == (u32)veneer && slot[3] == (u32)(veneer >> 32);
}

static int install_cine_hook(u32 idx, u64 site, u32 old_word, u32 link, u64 veneer)
{
    FM_FocusPatchResult *tr = &FM_cineOverlay.trampoline[idx];
    FM_FocusPatchResult *hr = &FM_cineOverlay.hook[idx];
    const u64 slot_addr = CINE_TRAMP_BASE + CINE_TRAMP_SIZE * (u64)idx;
    volatile u32 *slot = (volatile u32 *)slot_addr;
    const u64 page = slot_addr & ~4095ul;

    tr->word = 0u;
    tr->par = FM_FocusPatch_translate(page);
    if ((tr->par & 1ul) || (tr->par & 0x0000fffffffff000ul) != page) {
        tr->result = CINE_TRAMP_NOT_WRITABLE;
        return 0;
    }

    if (trampoline_matches(slot, veneer)) {
        tr->result = CINE_TRAMP_ALREADY_WRITTEN;
        tr->word = slot[0];
    } else {
        for (u32 w = 0u; w < 4u; ++w) {
            if (slot[w] != 0u) {
                tr->result = CINE_TRAMP_SLOT_NOT_ZERO;
                tr->word = slot[w];
                return 0;
            }
        }
        slot[0] = CINE_TRAMP_LDR_X16;
        slot[1] = CINE_TRAMP_BR_X16;
        slot[2] = (u32)veneer;
        slot[3] = (u32)(veneer >> 32);
        FM_FocusPatch_syncCode(slot_addr, CINE_TRAMP_SIZE);
        tr->word = slot[0];
        tr->result = trampoline_matches(slot, veneer) ? CINE_TRAMP_WRITTEN : CINE_TRAMP_WRITE_FAILED;
        if (tr->result != CINE_TRAMP_WRITTEN)
            return 0;
    }

    const FM_FocusPatchHook hook = {site, slot_addr, old_word, link};
    FM_FocusPatch_apply(&hook, hr);
    return hr->result == FM_FOCUS_PATCH_WRITTEN ||
           hr->result == FM_FOCUS_PATCH_ALREADY_WRITTEN;
}

void FM_CineOverlay_start(void)
{
    if (FM_cineOverlay.installed)
        return;

    int ok0 = install_cine_hook(0u, SITE_OSD_CONVERT, OLD_OSD_CONVERT, 1u,
                                (u64)(uintptr_t)&FM_cineOsdSubmitVeneer);
    int ok1 = install_cine_hook(1u, SITE_LCDC_ZEBRA, OLD_LCDC_ZEBRA, 0u,
                                (u64)(uintptr_t)&FM_cineLcdcZebraHook);
    if (ok0 && ok1)
        FM_cineOverlay.installed = 1u;
}
