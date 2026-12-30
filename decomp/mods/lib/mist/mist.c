/* MIST FILTER (x70_mist.h): integer pipeline, camera-independent. The model and its parameters are the host
 * prototype's final ones (tests/reference_mist.py, params.json); tests/test_host.py compares the compiled
 * pixels with it.
 */
#include "x70_mist.h"
#include "fm_color.h"

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned long long u64;
typedef long long s64;
typedef __UINTPTR_TYPE__ address;

#define EINVAL_RESULT (-22)
#define ENOMEM_RESULT (-12)
#define Q12 4096u
#define LUMA_R 13933u                  /* Rec.709 luminance weights, Q16 */
#define LUMA_G 46871u
#define LUMA_B 4732u

static int overlap(address a, u32 an, address b, u32 bn) { return a < b + bn && b < a + an; }

/* Code size: the once-a-setting and once-a-shot code is compiled for size (GCC), the per-pixel loops for speed. */
#if defined(__GNUC__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif
#if defined(__GNUC__) && !defined(__clang__)
#define COLD _Pragma("GCC push_options") _Pragma("GCC optimize (\"Os\")")
#define HOT _Pragma("GCC pop_options")
#else
#define COLD
#define HOT
#endif

COLD

/* ---- Table math: integer log2 / exp2 (prepare only). ---- */

/* log2(n), Q24, for n >= 1. */
static s32 log2_q24(u32 n)
{
    u32 p = 31, i;
    u64 m;
    s32 result;
    while (!(n >> p)) --p;
    m = p <= 30 ? (u64)n << (30 - p) : (u64)n >> 1;
    result = (s32)(p << 24);
    for (i = 0; i < 24; ++i) {
        m = (m * m) >> 30;
        if (m >= (2ull << 30)) { m >>= 1; result += 1 << (23 - i); }
    }
    return result;
}

/* 2^(2^-i) in Q30, i = 1..24. */
static const u32 root_powers[24] = {
    1518500250u, 1276901417u, 1170923762u, 1121280436u, 1097253708u, 1085434106u,
    1079572136u, 1076653033u, 1075196443u, 1074468888u, 1074105294u, 1073923544u,
    1073832680u, 1073787251u, 1073764537u, 1073753181u, 1073747502u, 1073744663u,
    1073743244u, 1073742534u, 1073742179u, 1073742001u, 1073741913u, 1073741868u
};

/* round(65535 * 2^y) for y <= 0 in Q24. */
static u32 exp2_q16(s32 y)
{
    u32 whole = (u32)((-(s64)y + (1 << 24) - 1) >> 24), fraction, i;
    u64 r = 1ull << 30;
    if (whole > 40) return 0;
    fraction = (u32)(y + (s32)(whole << 24));
    for (i = 0; i < 24; ++i)
        if (fraction & (1u << (23 - i))) r = (r * root_powers[i]) >> 30;
    r >>= whole;
    return (u32)((r * 65535 + (1u << 29)) >> 30);
}

/* sRGB decode of v/1000 of full scale, Q16 (v = 1000 * code, or 1000 * code - 500 for a midpoint). */
static u32 srgb_linear(u32 v, s32 base)
{
    if (v <= 10315u)                                      /* 0.04045 * 255 * 1000 */
        return (v * 65535u + 1644390u) / 3288600u;        /* v / 1000 / 255 / 12.92 */
    return exp2_q16((s32)(((s64)(log2_q24(v + 14025u) - base) * 12) / 5));
}

/* Nearest code of a linear Q16 value: the largest code whose midpoint is <= v (binary search). */
static u32 encode_search(const struct x70_mist_tables *t, u32 v)
{
    u32 low = 0, high = 255;
    while (low < high) {
        u32 code = (low + high + 1) >> 1;
        if (t->midpoint[code] <= v) low = code; else high = code - 1;
    }
    return low;
}

/* The same from the inverse table: a lookup and at most a step or two. */
static __attribute__((always_inline)) inline u32 encode(const struct x70_mist_tables *t, u32 v)
{
    u32 code = t->inverse[v >> 4];
    while (code < 255 && t->midpoint[code + 1] <= v) ++code;
    return code;
}

#define LUM(r, g, b) ((u32)(((u32)LUMA_R * (r) + (u32)LUMA_G * (g) + (u32)LUMA_B * (b)) >> 16))

static u32 isqrt64(u64 n) NOINLINE;
static void blur2d(u16 *plane, u16 *scratch, u32 mw, u32 mh, u32 q8, u32 passes);
static void dilate(const u16 *in, u16 *out, u16 *scratch, u32 mw, u32 mh, u32 radius);

/* x^2 (3 - 2x), x Q16 clamped to [0, 1]: Q16. */
static u32 smooth(s64 x)
{
    u64 v;
    if (x <= 0) return 0;
    if (x >= 65536) return 65536;
    v = (u64)x * (u64)x >> 16;
    return (u32)(v * (196608u - 2 * (u64)x) >> 16);
}

/* The direct light's share d = 1 - (w_n + w_m + w_f) / eta, Q16. */
static u32 direct_share(const struct x70_mist_config *c)
{
    u64 taken = ((u64)c->weight[0] + c->weight[1] + c->weight[2]) * Q12 / c->eta;
    if (c->highlights) return 65536;                         /* nothing of the picture is spread */
    return taken >= 65536 ? 0 : (u32)(65536 - taken);
}

static u32 luma_gain(const struct x70_mist_config *c)
{
    return LUM(c->gain[0], c->gain[1], c->gain[2]);          /* Q12 */
}

static int config_valid(const struct x70_mist_config *c)
{
    return c->reduction >= 2 && c->reduction <= 64 && !(c->reduction & 1) &&
        (!c->scale || (c->scale >= 64 && c->scale <= 512)) &&
        c->sigma[0] && c->sigma[0] <= c->sigma[1] && c->sigma[1] <= c->sigma[2] && c->sigma[2] <= 16384 &&
        c->weight[0] + c->weight[1] + c->weight[2] <= 65536 && c->eta >= Q12 / 2 && c->eta <= Q12 &&
        c->passes >= 1 && c->passes <= 4 && c->saturation <= 2 * Q12 &&
        c->gain[0] <= 2 * Q12 && c->gain[1] <= 2 * Q12 && c->gain[2] <= 2 * Q12 &&
        c->knee >= 32768 && c->knee < 65536 && c->core_gain > 256 && c->core_gain <= 64 * 256 &&
        c->shoulder_gain >= 2 && c->shoulder_gain <= 4096 && c->core_radius >= 1 && c->core_radius <= 32 &&
        c->clip_window && c->clip_window <= 16384 && c->ring_radius >= 1 && c->ring_radius <= 4 &&
        c->ring_power >= 1 && c->ring_power <= 32 && c->veil <= 65535 && c->lift <= 65535 && c->highlights <= 1;
}

/* About 2^32 / d for 2 <= d < 2^16 (relative error below 2^-15) without a division: d normalized to
 * [2^15, 2^16), a linear seed and two Newton steps. */
static u32 reciprocal(u32 d)
{
    u32 s = 0, x;
    u64 e;
    if (d < 2) return 0xffffffffu;
    if (d < 0x100u) { d <<= 8; s += 8; }
    if (d < 0x1000u) { d <<= 4; s += 4; }
    if (d < 0x4000u) { d <<= 2; s += 2; }
    if (d < 0x8000u) { d <<= 1; s += 1; }
    x = 185043u - ((d * 61681u) >> 15);                     /* 1 / D ~ 48/17 - 32/17 D, D = d / 2^16; Q16 */
    e = (u64)d * x >> 16; x = (u32)((u64)x * (131072u - e) >> 16);
    e = (u64)d * x >> 16; x = (u32)((u64)x * (131072u - e) >> 16);
    return x >= (0xffffffffu >> s) ? 0xffffffffu : x << s;
}

/* x / d rounded toward zero, for |x| < 2^31, from inv ~ 2^32 / d. */
static s32 divided(s32 x, u32 inv)
{
    u32 q = (u32)(((u64)(u32)(x < 0 ? -x : x) * inv) >> 32);
    return x < 0 ? -(s32)q : (s32)q;
}

/* Draft shots (tables->ready == 2) use a reciprocal table in shoulder[][]: the power of the direct share
 * chroma needs the two reciprocals per cell, and one Newton step from a 256-entry seed is well within the
 * draft's tolerance. Full-size shots keep the exact reciprocal (byte-identical output). */
static __attribute__((always_inline)) inline u32 dr_recip(const struct x70_mist_tables *t, u32 d)
{
    if (!(t->draft & 2u)) return reciprocal(d);
    const u32 *lut = (const u32 *)(const void *)t->shoulder;
    u32 s = 0, x, e;
    if (d < 2) return 0xffffffffu;
    if (d < 256u) return lut[d];
    if (d < 0x1000u) { d <<= 4; s += 4; }
    if (d < 0x4000u) { d <<= 2; s += 2; }
    if (d < 0x8000u) { d <<= 1; s += 1; }
    x = lut[256 + ((d >> 7) - 256)];
    e = (u32)(((u64)d * x) >> 16);
    x = (u32)(((u64)x * (131072u - e)) >> 16);
    return x >= (0xffffffffu >> s) ? 0xffffffffu : x << s;
}

static void draft_luts(struct x70_mist_tables *t)
{
    u32 *lut = (u32 *)(void *)t->shoulder;
    u32 k;
    if (t->draft & 2u) return;
    for (k = 1; k < 256; ++k) lut[k] = reciprocal(k);
    lut[0] = 0;
    for (k = 0; k < 256; ++k) lut[256 + k] = reciprocal(32832u + k * 128u);
    t->draft |= 2u;
}

/* A shot at the draft width takes the draft path even through x70_mist_prepare: mark it before the light
 * rows and build the reciprocal table in the now free shoulder memory. */
static void draft_light(struct x70_mist_tables *t, const struct x70_mist_raster *p)
{
    if (p->width <= 768u && !(t->draft & 4u)) t->draft |= 1u;
    if (t->draft & 1u) draft_luts(t);
}

/* Chroma per luma (Cb, Cr; Q12) of light of linear RGB color `rgb` (any scale): the codes of the color at
 * luminance 0.25, as lib/halation's tint. `lum` is LUM of the same rgb. */
static void chroma_of(const struct x70_mist_tables *t, const u32 rgb[3], u32 lum, s32 *cb, s32 *cr)
{
    u32 code[3], i, inv, y;
    s32 cbb, crr;
    *cb = *cr = 0;
    if (!lum) return;
    inv = dr_recip(t, lum);
    for (i = 0; i < 3; ++i) {
        u32 v = rgb[i] > 65535 ? 65535 : rgb[i];            /* v * 16384 < 2^30 */
        u64 n = ((u64)(v * 16384u + lum / 2) * inv) >> 32;
        code[i] = encode(t, n > 65535 ? 65535 : (u32)n);
    }
    y = (19595u * code[0] + 38470u * code[1] + 7471u * code[2] + 32768u) >> 16;
    cbb = (s32)((u32)(32768u * code[2]) - 11058u * code[0] - 21710u * code[1] + 32768u) >> 16;
    crr = (s32)((u32)(32768u * code[0]) - 27439u * code[1] - 5329u * code[2] + 32768u) >> 16;
    if (y > 65535) y = 65535;
    if (!y) return;
    inv = dr_recip(t, y);
    *cb = divided(cbb * 4096, inv);
    *cr = divided(crr * 4096, inv);
}

/* tanh(x) for x >= 0 in Q16, Q16: (1 - e^-2x) / (1 + e^-2x). */
static u32 tanh_q16(u64 x)
{
    u64 y = x * 2 * 94548u >> 16;                         /* 2x log2(e), Q16 (1.4427 = 94548 Q16) */
    u32 t = y >= (40u << 16) ? 0 : exp2_q16(-(s32)(y << 8));
    return (u32)(((u64)(65535 - t) << 16) / (65535 + t));
}

#define TABLE_BAND 32u
/* look[][][] rows end - TABLE_BAND .. end - 1 for a shadow light `veil` (Q16): every row, or (a new veil) only the luma rows it reaches. Per luma code k and light code h:
 * A = d Y + L, C = A + b(Y) max(Y - A, 0) + shadow(Y) veil, times the gain's luminance; the chroma scale
 * follows the direct share D (d, plus what retention gives back) through the gamma encoding and its
 * dilution by the light added; add is the luma the fields' light L itself adds. */
static void build_tables(struct x70_mist_tables *t, u32 veil, int all, u32 end, u32 h_end)
{
    const struct x70_mist_config *c = &t->config;
    u32 k, h, d = direct_share(c), gl = luma_gain(c), sat = c->saturation, *frac = t->scratch_frac;
    s32 *logs = t->scratch_logs;
    if (end == TABLE_BAND) t->veil_built = ~0u;      /* until the last band: a rebuild cut short is redone */
    for (k = end - TABLE_BAND; k < end; ++k) {
        u32 y = t->linear[k], yd, sv, rk;
        s32 logk;
        if (!all && !t->shadow[k])
            continue;
        yd = (u32)((u64)y * d >> 16);                /* D Y (Q16) */
        sv = (u32)((u64)t->shadow[k] * veil >> 16);  /* this shot's shadow light */
        rk = t->retain[k];
        logk = logs[k];
        for (h = 0; h < h_end; ++h) {
            u32 l = t->linear[h], a = yd + l, deficit = y > a ? y - a : 0;
            u32 back = (rk * deficit) >> 16;
            u32 pre = a + back + sv, lit = pre > l ? pre - l : 0;
            u32 v = (pre * gl) >> 12, nol = (lit * gl) >> 12;
            u32 out = encode(t, v > 65535 ? 65535 : v), cs = 0, base;
            base = encode(t, nol > 65535 ? 65535 : nol);
            t->look[2][k][h] = (unsigned char)(out > base ? out - base : 0);
            if (k && out) {
                /* D gl Y: the pixel's own light in the output; its chroma scales as (D gl)^(1/2.4) and is
                 * diluted by (D gl Y / C)^(1 - 1/2.4) (codes' logs). */
                u32 own = ((yd + back) * gl) >> 12;
                u32 oc = encode(t, own > 65535 ? 65535 : own);
                if (oc) {
                    /* (5 a + 7 b) / 12 without a 64-bit division: x 5461 / 65536. */
                    s32 e = (s32)((((s64)(logs[oc] - logk)) * 5 + ((s64)(logs[oc] - logs[out])) * 7) * 5461 >> 16);
                    u32 whole, f;
                    u64 scale;
                    if (e > 0) e = 0;
                    whole = (u32)(-e) >> 24;
                    f = ((u32)(-e) >> 16) & 255;
                    scale = whole > 15 ? 0 : (u64)frac[f] >> whole;
                    scale = scale * sat >> 12;
                    cs = (u32)((scale * 128 + 32768) >> 16);
                    if (cs > 255) cs = 255;
                }
            }
            t->look[0][k][h] = (unsigned char)out;
            t->look[1][k][h] = (unsigned char)cs;
        }
    }
    if (end == 256) {
        t->veil_built = veil;
        if (t->ready == 2u) t->ready = 1u;
    }
}

/* The inverse shoulder: u = (Y - knee) / (1 - knee), M = 1 / max(1 - (1 - 1/A) s(u), 1/A),
 * e / Y = (Cg - 1) tanh((M - 1) g / (Cg - 1)), by linear luminance bin (1/256) and gate (1/16).
 * A draft skips it until the analysis finds active cells (source stage). */
static void build_shoulder(struct x70_mist_tables *t)
{
    const struct x70_mist_config *c = &t->config;
    u32 k, g;
    for (k = 0; k < 256; ++k) {
        u32 y = k * 256 + 128;
        u64 s = smooth(((s64)y - c->knee) * 65536 / (65536 - c->knee));
        u64 den = 65536 - s * (c->shoulder_gain - 1) / c->shoulder_gain, m;
        u64 floor = 65536 / c->shoulder_gain;
        if (den < floor) den = floor;
        m = ((u64)1 << 32) / den;                                                  /* M, Q16 */
        for (g = 0; g <= X70_MIST_E_STEPS; ++g) {
            u64 cg1 = (u64)c->core_gain * 256 - 65536;                             /* Cg - 1, Q16 */
            u64 x = (m - 65536) * g / X70_MIST_E_STEPS;                            /* (M - 1) g, Q16 */
            u64 e = (u64)tanh_q16((x << 16) / cg1) * cg1 >> 16;                    /* Q16 */
            e >>= 4;                                                               /* Q12 */
            t->shoulder[k][g] = (u16)(e > 65535 ? 65535 : e);
        }
    }
}

static int prepare_tables(const struct x70_mist_config *c, struct x70_mist_tables *t)
{
    u32 k, gl, d;
    s32 srgb_base;
    if (!c || !t || (((address)c | (address)t) & 3) || (address)t > ~(address)0 - sizeof(*t) ||
        overlap((address)c, sizeof(*c), (address)t, sizeof(*t)) || !config_valid(c))
        return EINVAL_RESULT;
    srgb_base = log2_q24(269025u);  /* Q24 denominator of (v + 14025) / 269025. */
    t->ready = 0;
    t->draft = 0;
    /* Keep the copy in core registers on the X-Processor Pro's still task. */
    for (k = 0; k < sizeof(*c); ++k)
        ((unsigned char *)&t->config)[k] = ((const unsigned char *)c)[k];
    for (k = 0; k < 256; ++k) {
        t->linear[k] = (u16)srgb_linear(1000u * k, srgb_base);
        t->midpoint[k] = (u16)(k ? srgb_linear(1000u * k - 500u, srgb_base) : 0);
    }
    t->linear[255] = 65535;
    for (k = 0; k < 4096; ++k)
        t->inverse[k] = (unsigned char)encode_search(t, k << 4);
    gl = luma_gain(c); d = direct_share(c);
    for (k = 0; k < 256; ++k) {
        u32 y = t->linear[k], x, b, i;
        u64 own;
        t->scratch_logs[k] = log2_q24(y ? y : 1);
        t->scratch_frac[k] = exp2_q16(-(s32)(k << 16));        /* 2^(-k/256), Q16 */
        t->shadow[k] = (u16)(65535 - (smooth(((s64)y - 5243) * 65536 / 14418) > 65535 ? 65535 :
                                      smooth(((s64)y - 5243) * 65536 / 14418)));   /* .08, .22 */
        b = smooth(((s64)y - c->knee) * 65536 / 5243);                              /* .08 */
        t->retain[k] = (u16)(65535 - (b > 65535 ? 65535 : b));
        t->chroma[k] = (u16)(k ? exp2_q16((s32)(((s64)(log2_q24(k) - log2_q24(255))) * (s32)c->ring_power)) : 0);
        own = (u64)y * d >> 16;
        own = own * gl >> 12;
        t->direct[k] = (unsigned char)encode(t, own > 65535 ? 65535 : (u32)own);
        for (x = k & 15, i = 0, b = 0; i < 4; ++i)                                  /* Bayer index */
            b |= (((x ^ (k >> 4)) >> i) & 1) << (2 * (3 - i) + 1) | (((k >> 4) >> i) & 1) << (2 * (3 - i));
        t->dither[k] = (u16)(b * 256 + 128);
    }
    {
        u32 rgb[3];
        s32 cb, cr;
        rgb[0] = c->gain[0]; rgb[1] = c->gain[1]; rgb[2] = c->gain[2];
        chroma_of(t, rgb, LUM(rgb[0], rgb[1], rgb[2]), &cb, &cr);
        t->overall[0] = (short)cb; t->overall[1] = (short)cr;
    }
    /* The composite look table and the shoulder table are built by the stages that need them: the light
     * stage (all rows, with this shot's veil, and only the light codes a draft uses) or the source stage. */
    t->veil_built = ~0u;
    t->ready = 2;
    return 0;
}

int x70_mist_prepare(const struct x70_mist_config *c, struct x70_mist_tables *t)
{
    return prepare_tables(c, t);
}

/* ---- Geometry and validation. ---- */

/* Plane roles (x70_mist.h): base R, G, B (Q14), extension R, G, B (Q11), F | B << 8, gate (bit 0: the core
 * mask), region. The analysis borrows the extension planes (state, queue, temporary) before the source
 * writes them; the blurs borrow F | B, gate and region once the source is done. */
enum { P_BASE = 0, P_EXT = 3, P_FB = 6, P_GATE = 7, P_REGION = 8, P_STATE = 3, P_QUEUE = 4, P_TEMP = 5 };
/* x70_mist_shot.flags, set by the analysis. */
enum { FLAG_BRIGHT = 1, FLAG_CLIPPED = 2, FLAG_REJECTED = 4, FLAG_CORES = 8 };
/* Accumulators of the source stage, per column: this cell row's sums (ROW_WORDS), then the ring means of the
 * last 2 ring_radius + 1 cell rows (RING_WORDS each), then the core sums of the last ring_radius + 1 rows
 * (CORE_WORDS each); x70_mist.h's X70_MIST_ACCUMULATORS. */
#define ROW_WORDS 14u
#define RING_WORDS 6u
#define CORE_WORDS 5u
#define EXTRACT_WORDS 5u
#define LUM16(r, g, b) ((LUMA_R * (r) + LUMA_G * (g) + LUMA_B * (b)) >> 16)    /* r, g, b <= 65535: 32-bit */

static int raster_valid(const struct x70_mist_raster *p)
{
    return p && !((address)p & 3) && p->data && !((address)p->data & 3) && p->width && p->height &&
        p->width <= 8192 && p->height <= 8192 && !(p->width & 1) && !(p->stride & 3) &&
        p->stride >= p->width * 2 && p->stride <= 65536 && (address)p->data <= ~(address)0 - p->height * p->stride;
}

int x70_mist_cells(const struct x70_mist_raster *p, const struct x70_mist_tables *t, u32 *columns, u32 *rows)
{
    u32 r;
    if (!raster_valid(p) || !t || ((address)t & 3) || (t->ready != 1 && t->ready != 2) || !columns || !rows)
        return EINVAL_RESULT;
    r = t->config.reduction;
    if (r < 4 || r > 64 || (r & 3)) return EINVAL_RESULT;  /* compositing tiles of whole pixel pairs */
    *columns = (p->width + r - 1) / r;
    *rows = (p->height + r - 1) / r;
    return 0;
}

static int workspace_valid(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 mw, u32 mh)
{
    u32 i, j, raster = p->height * p->stride, need = mw * mh, half = 3 * ((mw + 1) / 2) * ((mh + 1) / 2), bytes;
    if (!w || ((address)w & 3) || !w->accumulators || ((address)w->accumulators & 3) || !w->shot ||
        ((address)w->shot & 7)) return EINVAL_RESULT;
    if (half > need) need = half;
    if (w->cells < need || w->cells > 65535 ||
        w->accumulator_capacity < X70_MIST_ACCUMULATORS(mw)) return ENOMEM_RESULT;
    bytes = w->accumulator_capacity * 4;
    if ((address)w->accumulators > ~(address)0 - bytes ||
        overlap((address)w->accumulators, bytes, (address)p->data, raster) ||
        overlap((address)w->accumulators, bytes, (address)t, sizeof(*t))) return EINVAL_RESULT;
    for (i = 0; i < X70_MIST_PLANES; ++i) {
        address a = (address)w->plane[i];
        u32 n = need * 2;
        if (!a || (a & 3) || a > ~(address)0 - n || overlap(a, n, (address)p->data, raster) ||
            overlap(a, n, (address)t, sizeof(*t)) || overlap(a, n, (address)w, sizeof(*w)) ||
            overlap(a, n, (address)w->shot, sizeof(*w->shot)) || overlap(a, n, (address)w->accumulators, bytes))
            return EINVAL_RESULT;
        for (j = 0; j < i; ++j)
            if (overlap(a, n, (address)w->plane[j], n)) return EINVAL_RESULT;
    }
    return 0;
}

static int stage_ready(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 *mw, u32 *mh)
{
    int status = x70_mist_cells(p, t, mw, mh);
    return status ? status : workspace_valid(p, t, w, *mw, *mh);
}

HOT

static u32 clip8(s32 v)
{
#if defined(__arm__)
    u32 r;
    __asm__("usat %0, #8, %1" : "=r"(r) : "r"(v));
    return r;
#else
    return v < 0 ? 0 : v > 255 ? 255 : (u32)v;
#endif
}

/* clip8(v >> 7) (arithmetic shift), in one instruction on ARM. */
static u32 clip8_q7(s32 v)
{
#if defined(__arm__)
    u32 r;
    __asm__("usat %0, #8, %1, asr #7" : "=r"(r) : "r"(v));
    return r;
#else
    v >>= 7;
    return v < 0 ? 0 : v > 255 ? 255 : (u32)v;
#endif
}

/* The rows a cell samples: every fourth (every other below 8-pixel cells), centered; the first of a cell's is
 * its base row (the source's base: every pixel, the cell's mean light), the rest only read bright pixels. */
#define ROW_FIRST(r) ((r) >= 8 ? 1u : 0u)
#define ROW_STEP(r) ((r) >= 8 ? 4u : 2u)
/* Rows of the image's mean (every fourth sampled one). */
#define SPARSE(y, r) (!((y) & 15) || ((y) & 15) == ROW_FIRST(r))

/* The lowest luma whose pixel can exceed the knee (any chroma; checked exhaustively for these knees). */
static u32 bright_luma(u32 knee) { return knee >= 55050 ? 200 : knee >= 45875 ? 100 : 64; }

/* Chroma offsets of a pixel pair (Cb, Cr bytes) to R, G, B. */
#define OFFSETS(pixel, dr, dg, db) do { \
        s32 cb_ = (s32)(((pixel) >> 16) & 255) - 128, cr_ = (s32)((pixel) >> 24) - 128; \
        struct fm_color_rgb_delta delta_ = fm_color_ycbcr601_chroma_to_rgb_delta(cb_, cr_); \
        dr = delta_.red; dg = delta_.green; db = delta_.blue; \
    } while (0)

/* floor(x / d) for the cell means, from inv = (2^32 - 1) / d: at most one below. */
static u32 scaled_down(u32 x, u32 inv) { return (u32)(((u64)x * inv) >> 32); }

/* ---- 1. Statistics: one pass over the sampled rows. ---- */

/* Clipped (low half) and bright (high half) pixels of a span of pairs, luma `cut` or more. */
static u32 bright_pixels(const u32 *q, const u32 *qe, const u16 *linear, u32 cut, u32 knee)
{
    u32 clipped = 0, bright = 0;
    while (q < qe) {
        u32 pixel = *q++, i;
        s32 dr, dg, db;
        if ((pixel & 255) < cut && ((pixel >> 8) & 255) < cut) continue;
        OFFSETS(pixel, dr, dg, db);
        for (i = 0; i < 2; ++i) {
            u32 luma = (pixel >> (8 * i)) & 255, rc, gc, bc;
            if (luma < cut) continue;
            rc = clip8((s32)luma + dr); gc = clip8((s32)luma + dg); bc = clip8((s32)luma + db);
            clipped += (rc & gc & bc) == 255;
            bright += ((54u * linear[rc] + 183u * linear[gc] + 19u * linear[bc]) >> 8) > knee;
        }
    }
    return clipped | bright << 16;
}

int x70_mist_extract(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 first, u32 count)
{
    u32 mw, mh, r, by, bx, y, knee, cut;
    const u16 *linear = t->linear;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    if (first > mh || count > mh - first) return EINVAL_RESULT;
    r = t->config.reduction;
    knee = t->config.knee;
    cut = bright_luma(knee);
    for (by = first; by < first + count; ++by) {
        u32 *acc = w->accumulators, y_end = by * r + r > p->height ? p->height : by * r + r, rows = 0, based = 0;
        u32 dense = 0, inv = 0, last = 0;
        u64 ir = 0, ig = 0, ib = 0;
        for (bx = 0; bx < EXTRACT_WORDS * mw; ++bx) acc[bx] = 0;
        for (y = by * r + ROW_FIRST(r); y < y_end; y += ROW_STEP(r), ++rows) {
            const u32 *row = (const u32 *)(p->data + y * p->stride);
            int base_row = !(rows & 1), sparse = SPARSE(y, r);
            dense += sparse;
            based += base_row;
            for (bx = 0; bx < mw; ++bx) {
                u32 x_end = bx * r + r > p->width ? p->width : bx * r + r, *a = acc + EXTRACT_WORDS * bx, hot = 0;
                const u32 *q = row + (bx * r >> 1), *qe = row + (x_end >> 1);
                if (base_row | sparse) {
                    /* Every pixel: the base's and the image's linear sums. */
                    u32 sr = 0, sg = 0, sb = 0;
                    while (q < qe) {
                        u32 pixel = *q++;
                        s32 l0 = (s32)(pixel & 255), l1 = (s32)((pixel >> 8) & 255), dr, dg, db;
                        OFFSETS(pixel, dr, dg, db);
                        sr += linear[clip8(l0 + dr)] + linear[clip8(l1 + dr)];
                        sg += linear[clip8(l0 + dg)] + linear[clip8(l1 + dg)];
                        sb += linear[clip8(l0 + db)] + linear[clip8(l1 + db)];
                        hot |= pixel & pixel << 1;
                    }
                    if (base_row) { a[0] += sr; a[1] += sg; a[2] += sb; }
                    if (sparse) { ir += sr; ig += sg; ib += sb; }
                } else
                    while (q < qe) { u32 pixel = *q++; hot |= pixel & pixel << 1; }
                /* Bit 7 (15) of hot: a luma of 192 or more; only such cells can hold a clipped or bright pixel
                 * when the cut is at least 192. */
                if ((hot & 0x8080) || cut < 192) {
                    u32 both = bright_pixels(row + (bx * r >> 1), qe, linear, cut, knee);
                    a[3] += both & 0xffff; a[4] += both >> 16;
                }
            }
        }
        w->shot->image[0] += ir; w->shot->image[1] += ig; w->shot->image[2] += ib;
        w->shot->samples += dense * p->width;
        for (bx = 0; bx < mw; ++bx) {
            u32 *a = acc + EXTRACT_WORDS * bx, at = by * mw + bx, i;
            u32 columns = bx * r + r > p->width ? p->width - bx * r : r, n = rows * columns;
            u32 f = a[3] ? (a[3] * 255 + n - 1) / n : 0, b = a[4] ? (a[4] * 255 + n - 1) / n : 0;
            w->plane[P_FB][at] = (u16)((f > 255 ? 255 : f) | (b > 255 ? 255 : b) << 8);
            if (columns * based != last) { last = columns * based; inv = last ? 0xffffffffu / (4 * last) : 0; }
            for (i = 0; i < 3; ++i) {
                u32 v = scaled_down(a[i], inv);                                          /* Q14 */
                w->plane[P_BASE + i][at] = (u16)(v > 65535 ? 65535 : v);
            }
        }
    }
    return 0;
}

COLD

/* ---- 2. Analysis on the cell plane (bright cells only). ---- */

/* The prototype's gate geometry, in its own units (a 1/16 plane of the picture: 16-pixel cells), converted to
 * this shot's cells, so the result does not depend on the cell size: the occupancy window (3% of the width,
 * rounded as the prototype rounds), the area limit of a bright component, and the radii of the reject
 * dilation, the core mask and the color ring. `scale` (Q8) is the picture's scale after the effect. */
struct geometry { u32 window, ring, mask, reject; u64 area_limit, area_scale; };

static u32 cells_of(u32 px16, u32 cell_q8)                /* round(16 px16 / cell), at least 1 */
{
    u32 v = (px16 * 16 * 256 + cell_q8 / 2) / cell_q8;
    return v ? v : 1;
}

static void geometry(const struct x70_mist_raster *p, const struct x70_mist_config *c, struct geometry *g)
{
    u32 scale = c->scale ? c->scale : 256, cell = c->reduction * scale;           /* cell, Q8 picture pixels */
    u32 width = (u32)(((u64)p->width * scale + 128) >> 8), pw = (width + 15) / 16, v = c->clip_window * pw;
    u32 r16 = v >> 16;
    if ((v & 0xffff) > 0x8000 || ((v & 0xffff) == 0x8000 && (r16 & 1))) ++r16;      /* round half to even */
    if (!r16) r16 = 1;
    g->window = cells_of(r16, cell);
    g->ring = cells_of(c->ring_radius, cell); if (g->ring > 4) g->ring = 4;
    g->mask = cells_of(c->ring_radius + 1, cell);
    g->reject = cells_of(1, cell);
    /* sum(B) > .005 pw^2 in 16-pixel cells: sum of this shot's B bytes (cell^2 / 255 each) x cell^2 against
     * .005 x 255 x pw^2 x 256 (Q16 cell^2 on both sides). */
    g->area_scale = (u64)cell * cell;
    g->area_limit = (u64)1275 * pw * pw * 256 * 65536 / 1000;
}

/* Phases 0..5 of the analysis, each bounded (one pass or two over the cell plane, or the bright cells). */
#define ANALYSE_PHASES 6u
static void analyse_phase(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 mw, u32 mh, u32 phase)
{
    const struct x70_mist_config *c = &t->config;
    struct x70_mist_shot *shot = w->shot;
    u32 n = mw * mh, i;
    u16 *fb = w->plane[P_FB], *gate = w->plane[P_GATE], *region = w->plane[P_REGION];
    u16 *state = w->plane[P_STATE], *queue = w->plane[P_QUEUE], *temp = w->plane[P_TEMP];
    struct geometry g;
    geometry(p, c, &g);
    if (phase == 0) {
        /* Clipped occupancy F (in gate), and whether anything is clipped or bright. */
        u32 bright = 0, clipped = 0;
        for (i = 0; i < n; ++i) {
            u32 v = fb[i];
            gate[i] = (u16)((v & 255) * 257);
            region[i] = 0;
            clipped |= v & 255;
            bright |= v >> 8;
        }
        shot->active = 0;
        shot->flags = (bright ? FLAG_BRIGHT : 0) | (clipped ? FLAG_CLIPPED : 0);
        return;
    }
    if (!(shot->flags & FLAG_BRIGHT)) return;            /* nothing above the knee: no extension, no core color */
    if (phase == 1) {
        /* f = Box_r(F) over the prototype's window, replicated edges. */
        if (shot->flags & FLAG_CLIPPED) blur2d(gate, region, mw, mh, g.window << 8, 1);
    } else if (phase == 2) {
        /* Bright components (8-connected cells with B > 0): rejected (state 2) when any cell's occupancy reaches
         * .15 or their area exceeds .005 pw^2 (the prototype's plane). Breadth-first; the queue keeps the cells. */
        for (i = 0; i < n; ++i) state[i] = 0;
        for (i = 0; i < n; ++i) {
            u32 head = 0, tail = 0, peak = 0, k, x = i % mw, y = i / mw;
            u64 area = 0;
            if (!(fb[i] >> 8) || state[i]) continue;
            queue[tail++] = (u16)i; state[i] = 1;
            while (head < tail) {
                u32 at = queue[head++];
                s32 dx, dy;
                x = at % mw; y = at / mw;
                if (gate[at] > peak) peak = gate[at];
                area += fb[at] >> 8;
                for (dy = -1; dy <= 1; ++dy)
                    for (dx = -1; dx <= 1; ++dx) {
                        s32 xx = (s32)x + dx, yy = (s32)y + dy;
                        u32 next;
                        if (xx < 0 || yy < 0 || xx >= (s32)mw || yy >= (s32)mh) continue;
                        next = (u32)yy * mw + (u32)xx;
                        if (state[next] || !(fb[next] >> 8)) continue;
                        state[next] = 1; queue[tail++] = (u16)next;
                    }
            }
            if (peak >= 9830 || area * g.area_scale > g.area_limit) {                 /* .15 */
                for (k = 0; k < tail; ++k) state[queue[k]] = 2;
                shot->flags |= FLAG_REJECTED;
            }
        }
    } else if (phase == 3) {
        /* Rejected components and their surround; the gate g = (1 - s((f - .02) / .13)) (1 - reject), Q16 with
         * bit 0 clear, only where B > 0 (nothing else reads it); the cores to color, F > 0 and g > 0. */
        u32 active = 0, cores = 0, rejected = shot->flags & FLAG_REJECTED;
        if (rejected) {
            for (i = 0; i < n; ++i) state[i] = state[i] == 2;
            dilate(state, temp, region, mw, mh, g.reject);
        }
        for (i = 0; i < n; ++i) {
            u32 v = 0;
            if ((fb[i] >> 8) && !(rejected && temp[i])) {
                u32 sm = smooth(((s64)gate[i] - 1311) * 65536 / 8520);
                v = (65536 - sm > 65535 ? 65535 : 65536 - sm) & ~1u;
            }
            gate[i] = (u16)v;
            state[i] = (u16)(v && (fb[i] & 255));
            active += v != 0;
            cores += state[i];
        }
        shot->active = active;
        if (cores) shot->flags |= FLAG_CORES;
    } else if (phase == 4) {
        /* Core mask m = D(F > 0 and g > 0): bit 0 of the gate of the active cells in it. */
        if (shot->flags & FLAG_CORES) {
            dilate(state, queue, region, mw, mh, g.mask);
            for (i = 0; i < n; ++i)
                if (gate[i] && queue[i]) gate[i] |= 1;
        }
    } else if (shot->active) {
        /* The cells whose ring color an active cell reads. */
        for (i = 0; i < n; ++i) state[i] = gate[i] != 0;
        dilate(state, region, temp, mw, mh, g.ring);
    }
}

int x70_mist_analyse(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w)
{
    u32 mw, mh, i;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    for (i = 0; i < ANALYSE_PHASES; ++i) analyse_phase(p, t, w, mw, mh, i);
    return 0;
}

HOT

/* ---- 3. The scatter source: the base came with the statistics; here the extension and the ring color,
 * on the cells near an active one only. ---- */

COLD

/* Ring color of a weighted sum, normalized to unit luminance: R, G, B ratios (Q12); neutral without weight. */
static void ratios(u32 r, u32 g, u32 b, u32 *h)
{
    u64 lum = ((u64)LUMA_R * r + (u64)LUMA_G * g + (u64)LUMA_B * b) >> 16, v;
    u32 i, in[3];
    in[0] = r; in[1] = g; in[2] = b;
    for (i = 0; i < 3; ++i) {
        v = lum ? (u64)in[i] * Q12 / lum : Q12;
        h[i] = (u32)(v > 65535 ? 65535 : v);
    }
}

/* Cell row y's extension (and its cores' recolouring) once the ring means of rows y - R .. y + R are in. */
static void finish(const struct x70_mist_workspace *w, u32 mw, u32 mh, u32 y, u32 radius, const u32 *rings,
    const u32 *cores)
{
    u32 x, span = 2 * radius + 1, i;
    s32 dx, dy, R = (s32)radius;
    for (x = 0; x < mw; ++x) {
        u32 at = y * mw + x, g = w->plane[P_GATE][at], h[3], sum[3] = {0, 0, 0}, set = (g & 1) * 3;
        const u32 *core;
        if (!(g >> 1)) {
            w->plane[P_EXT][at] = w->plane[P_EXT + 1][at] = w->plane[P_EXT + 2][at] = 0;
            continue;
        }
        for (dy = -R; dy <= R; ++dy) {
            s32 yy = (s32)y + dy;
            const u32 *row = rings + (u32)(yy < 0 ? 0 : yy >= (s32)mh ? (s32)mh - 1 : yy) % span * RING_WORDS * mw;
            for (dx = -R; dx <= R; ++dx) {
                s32 xx = (s32)x + dx;
                const u32 *e = row + RING_WORDS * (u32)(xx < 0 ? 0 : xx >= (s32)mw ? (s32)mw - 1 : xx) + set;
                if (!dx && !dy) continue;
                sum[0] += e[0]; sum[1] += e[1]; sum[2] += e[2];
            }
        }
        ratios(sum[0], sum[1], sum[2], h);
        core = cores + (y % (radius + 1)) * CORE_WORDS * mw + CORE_WORDS * x;
        for (i = 0; i < 3; ++i) {
            /* Extension Q11 (to 32: a core's dilated energy reaches 15 Y), fine enough that its faint outer
             * field does not end in a visible step on black. */
            u64 ext = ((u64)core[0] * h[i] >> 12) >> 5;
            w->plane[P_EXT + i][at] = (u16)(ext > 65535 ? 65535 : ext);
            if (g & 1) {
                /* The core's own light takes the ring color: I + a (Y h - I), a = min(e / Y, 1). */
                s32 v = (s32)w->plane[P_BASE + i][at] + (s32)(h[i] * core[1] >> 12) - (s32)core[2 + i];
                w->plane[P_BASE + i][at] = (u16)(v < 0 ? 0 : v > 65535 ? 65535 : v);
            }
        }
    }
}

HOT

int x70_mist_source(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 first, u32 count)
{
    const struct x70_mist_config *c;
    u32 mw, mh, r, by, bx, y, x, knee, radius, R, *acc, *rings, *cores;
    const u16 *linear = t->linear;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    if (first > mh || count > mh - first) return EINVAL_RESULT;
    if (t->ready == 2u && w->shot->active && first == 0)
        build_shoulder((struct x70_mist_tables *)(void *)t);
    c = &t->config;
    r = c->reduction;
    knee = c->knee;
    {
        struct geometry g;
        geometry(p, c, &g);
        R = g.ring;
    }
    radius = (c->core_radius * p->width * 2 + 1280) / 2560;            /* round(3 W / 1280) */
    if (!radius) radius = 1;
    acc = w->accumulators;
    rings = acc + ROW_WORDS * mw;
    cores = rings + RING_WORDS * (2 * R + 1) * mw;
    for (by = first; by < first + count; ++by) {
        const u16 *region = w->plane[P_REGION] + by * mw, *gate = w->plane[P_GATE] + by * mw;
        u32 *ring = rings + by % (2 * R + 1) * RING_WORDS * mw, *core = cores + by % (R + 1) * CORE_WORDS * mw;
        u32 y_end = by * r + r > p->height ? p->height : by * r + r, rows = 0, based = 0;
        if (w->shot->active) {
            for (bx = 0; bx < mw; ++bx)
                if (region[bx])
                    for (x = 0; x < ROW_WORDS; ++x) acc[ROW_WORDS * bx + x] = 0;
            for (y = by * r + ROW_FIRST(r); y < y_end; y += ROW_STEP(r), ++rows) {
                const u32 *row = (const u32 *)(p->data + y * p->stride);
                int base_row = !(rows & 1);
                based += base_row;
                for (bx = 0; bx < mw; ++bx) {
                    u32 g = gate[bx] & ~1u, m = gate[bx] & 1, *a = acc + ROW_WORDS * bx;
                    u32 x_end = bx * r + r > p->width ? p->width : bx * r + r;
                    if (!region[bx]) continue;
                    for (x = bx * r; x < x_end; x += 2) {
                        u32 pixel = row[x >> 1], i;
                        s32 dr, dg, db;
                        /* Below luma 100 a pixel is neither a ring sample (Y > .4) nor above the knee. */
                        if ((pixel & 255) < 100 && ((pixel >> 8) & 255) < 100) continue;
                        OFFSETS(pixel, dr, dg, db);
                        for (i = 0; i < 2; ++i) {
                            u32 luma = (pixel >> (8 * i)) & 255, rgb[3], lum, k, e, gi, mx, mn;
                            if (luma < 100) continue;
                            rgb[0] = linear[clip8((s32)luma + dr)]; rgb[1] = linear[clip8((s32)luma + dg)];
                            rgb[2] = linear[clip8((s32)luma + db)];
                            lum = (54 * rgb[0] + 183 * rgb[1] + 19 * rgb[2]) >> 8;
                            mx = rgb[0] > rgb[1] ? rgb[0] : rgb[1]; if (rgb[2] > mx) mx = rgb[2];
                            if (lum > 26214 && mx < 62259) {                               /* .4, .95 */
                                u32 v, v16;
                                mn = rgb[0] < rgb[1] ? rgb[0] : rgb[1]; if (rgb[2] < mn) mn = rgb[2];
                                v = lum * lum >> 16;
                                v16 = v * t->chroma[(mx - mn) * 255 / mx] >> 16;
                                a[0] += v * rgb[0] >> 16; a[1] += v * rgb[1] >> 16; a[2] += v * rgb[2] >> 16;
                                a[3] += v16 * rgb[0] >> 16; a[4] += v16 * rgb[1] >> 16; a[5] += v16 * rgb[2] >> 16;
                            }
                            if (lum <= knee || !g) continue;
                            gi = g >> 12;
                            k = t->shoulder[lum >> 8][gi];
                            if (gi < X70_MIST_E_STEPS)
                                k += (u32)(((s32)t->shoulder[lum >> 8][gi + 1] - (s32)k) * (s32)(g & 4095) >> 12);
                            e = (u32)((u64)k * lum >> 12);                                   /* Q16 */
                            a[6] += e;
                            if (e > a[7]) a[7] = e;
                            if (k >= 2048) { ++a[8]; a[13] += e; }
                            if (m && base_row) {
                                u32 s = k > Q12 ? Q12 : k;
                                a[9] += s * lum >> 12;
                                a[10] += s * rgb[0] >> 12; a[11] += s * rgb[1] >> 12; a[12] += s * rgb[2] >> 12;
                            }
                        }
                    }
                }
            }
            for (bx = 0; bx < mw; ++bx) {
                u32 *a = acc + ROW_WORDS * bx, i, inv, g = gate[bx] & ~1u;
                u32 columns = bx * r + r > p->width ? p->width - bx * r : r, n = rows * columns;
                u32 height = y_end - by * r, area = columns * height;
                u64 mean = 0;
                if (!region[bx]) continue;
                /* Ring means in 1/16 steps (dim rings keep their color). */
                inv = n ? 0xffffffffu / n : 0;
                for (i = 0; i < RING_WORDS; ++i) ring[RING_WORDS * bx + i] = scaled_down(a[i] << 4, inv);
                if (!g) continue;
                if (a[7]) {
                    /* The dilated extension: the cell's energy, plus its cores grown by the dilation radius
                     * (one compact core of the cell's extended area, at the cell's largest value). */
                    u64 cells = (u64)a[8] * area / n, rho = isqrt64(cells * 20861 >> 16);       /* 1/pi Q16 */
                    u64 grow = (205887u * (2 * rho * radius + (u64)radius * radius)) >> 16;      /* pi Q16 */
                    /* A cell full of core grows nothing (its neighbors are core too); an isolated core may
                     * grow into the cell and past it: the room is the expanded cell scaled by its empty share. */
                    u64 empty = area > cells ? area - cells : 0;
                    u64 cap = (u64)(columns + 2 * radius) * (height + 2 * radius) * empty / area;
                    if (grow > cap) grow = cap;
                    /* The ring the dilation adds: halfway between the cores' mean and the cell's peak (the peak
                     * for a flat core such as a lamp, less around a smooth bright gradient such as a sun behind
                     * cloud), or the peak without a core. */
                    u64 edge = a[8] ? (a[13] / a[8] + a[7]) / 2 : a[7];
                    mean = ((u64)a[6] * area / n + edge * grow) / area;                         /* Q16 */
                }
                core[CORE_WORDS * bx] = (u32)mean;
                inv = based ? 0xffffffffu / (4 * based * columns) : 0;
                for (i = 0; i < 4; ++i) core[CORE_WORDS * bx + 1 + i] = scaled_down(a[9 + i], inv);     /* Q14 */
            }
        }
        if (by >= R) finish(w, mw, mh, by - R, R, rings, cores);
        if (by == mh - 1)
            for (y = mh > R ? mh - R : 0; y < mh; ++y) finish(w, mw, mh, y, R, rings, cores);
    }
    return 0;
}

COLD

/* ---- 4. Fields. ---- */

static u32 isqrt64(u64 n)
{
    u64 r = 0, bit = 1ull << 62;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; } else r >>= 1;
        bit >>= 2;
    }
    return (u32)r;
}

/* Separable max of a 0/1 plane over a (2 radius + 1)^2 square (clipped at the edges), in -> out through
 * scratch: a running count per row and column. */
static void dilate(const u16 *in, u16 *out, u16 *scratch, u32 mw, u32 mh, u32 radius)
{
    u32 pass, line, k, lines, n, stride;
    for (pass = 0; pass < 2; ++pass) {
        const u16 *src = pass ? scratch : in;
        u16 *dst = pass ? out : scratch;
        lines = pass ? mw : mh; n = pass ? mh : mw; stride = pass ? mw : 1;
        for (line = 0; line < lines; ++line) {
            const u16 *s = src + (pass ? line : line * mw);
            u16 *d = dst + (pass ? line : line * mw);
            u32 count = 0;
            for (k = 0; k < radius && k < n; ++k) count += s[k * stride] != 0;
            for (k = 0; k < n; ++k) {
                if (k + radius < n) count += s[(k + radius) * stride] != 0;
                d[k * stride] = (u16)(count != 0);
                if (k >= radius) count -= s[(k - radius) * stride] != 0;
            }
        }
    }
}

/* The box radius (Q8) whose `passes` passes approximate a Gaussian of sigma `q8` cells. */
static u32 box_radius(u32 q8, u32 passes)
{
    u64 n = 65536u + (u64)12 * q8 * q8 / passes;          /* (1 + 12 sigma^2 / passes), Q16 */
    u32 root = isqrt64(n);                                /* Q8 */
    return root > 256 ? (root - 256) / 2 : 0;
}

HOT

/* One replicate-edge box of radius l + f (box(l) * (1 - f) + box(l + 1) * f, weights a and b, Q12) along n
 * samples; the interior without edge clamps. */
static void box1(const u16 *in, u16 *out, u32 n, u32 stride, u32 l, u32 a, u32 b)
{
    u32 x, sum = 0;
    s32 last = (s32)n - 1, i;
#define AT(k) in[(u32)((k) < 0 ? 0 : (k) > last ? last : (k)) * stride]
    for (i = -(s32)l; i <= (s32)l; ++i) sum += AT(i);
    for (x = 0; x < n; ++x) {
        if (x == l + 1 && (s32)(x + l + 1) <= last) {
            /* Interior: x - l - 1 >= 0 and x + l + 1 <= last. */
            const u16 *lo = in + (x - l - 1) * stride, *hi = in + (x + l + 1) * stride;
            u16 *o = out + x * stride;
            u32 runs = (u32)last - l - x;
            x += runs;
            while (runs--) {
                u32 high = *hi;
                *o = (u16)((sum * a + (*lo + high) * b + 2048) >> 12);
                sum += high - lo[stride];
                lo += stride; hi += stride; o += stride;
            }
            if (x >= n) break;
        }
        out[x * stride] = (u16)((sum * a + (AT((s32)x - (s32)l - 1) + AT((s32)x + (s32)l + 1)) * b + 2048) >> 12);
        sum += AT((s32)x + (s32)l + 1);
        sum -= AT((s32)x - (s32)l);
    }
#undef AT
}

/* `passes` boxes of radius q8 (Q8) along both axes, in place through scratch. Q12 weights: (2l + 1) a + 2 b <=
 * 4096, so sum x a stays within 32 bits and no output exceeds 65535. */
static void blur2d(u16 *plane, u16 *scratch, u32 mw, u32 mh, u32 q8, u32 passes)
{
    u32 pass, y, x, l = q8 >> 8, f = q8 & 255, a, b;
    if (!q8) return;
    a = (u32)((((u64)(256 - f) << 24) / (2 * l + 1) + ((u64)f << 24) / (2 * l + 3)) >> 20);
    b = (u32)(((u64)f << 24) / (2 * l + 3) >> 20);
    for (pass = 0; pass < passes; ++pass) {
        for (y = 0; y < mh; ++y) box1(plane + y * mw, scratch + y * mw, mw, 1, l, a, b);
        for (x = 0; x < mw; ++x) box1(scratch + x, plane + x, mh, mw, l, a, b);
    }
}

COLD

/* Sigma (Q8 cells) of a sigma given as Q16 of the raster width. */
static u32 sigma_cells(const struct x70_mist_raster *p, const struct x70_mist_config *c, u32 sigma)
{
    u32 scale = c->scale ? c->scale : 256;
    return (u32)((u64)sigma * p->width * scale / ((u64)c->reduction * 65536u));
}

/* Bilinear (center-aligned) taps of a half-resolution plane at full-resolution cell x: offsets 0.25/0.75. */
static void half_taps(u32 x, u32 n2, u32 *i0, u32 *i1, u32 *w1)
{
    if (x & 1) { *i0 = x >> 1; *i1 = (x >> 1) + 1 < n2 ? (x >> 1) + 1 : n2 - 1; *w1 = 64; }
    else { *i0 = x ? (x >> 1) - 1 : 0; *i1 = x >> 1; *w1 = x ? 192 : 256; }
}

/* sqrt(b^2 - a^2) for Q8 sigmas, b >= a. */
static u32 rest(u32 b, u32 a) { return b > a ? isqrt64((u64)b * b - (u64)a * a) : 0; }

HOT

/* Phases of one field's blur: the half-resolution planes, the far field, the mid field, their weighted sum,
 * the near field, and the sum of all three into the plane. */
#define BLUR_PHASES 6u
static void blur_phase(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 mw, u32 mh, u32 which, u32 phase)
{
    const struct x70_mist_config *c = &t->config;
    u32 mw2 = (mw + 1) / 2, mh2 = (mh + 1) / 2, q = mw2 * mh2, x, y, sigma;
    u32 ends = p->width <= 768u && c->passes > 2u ? 2u : c->passes;  /* draft: the far and near fields' 2 passes */
    u16 *plane = w->plane[which], *far = w->plane[P_REGION], *scratch = far + q, *mid = scratch + q;
    if (which >= 3 && !w->shot->active) return;            /* no active cell: an extension of zeros */
    if (which < 3 && c->highlights) return;                 /* HIGHLIGHTS ONLY: the base is not spread */
    if (phase == 0) {
        for (y = 0; y < mh2; ++y)
            for (x = 0; x < mw2; ++x) {
                u32 x0 = 2 * x, y0 = 2 * y, x1 = x0 + 1 < mw ? x0 + 1 : x0, y1 = y0 + 1 < mh ? y0 + 1 : y0;
                far[y * mw2 + x] = mid[y * mw2 + x] = (u16)((plane[y0 * mw + x0] + plane[y0 * mw + x1] +
                                                             plane[y1 * mw + x0] + plane[y1 * mw + x1] + 2) >> 2);
            }
    } else if (phase == 1) {
        blur2d(far, scratch, mw2, mh2, box_radius(sigma_cells(p, c, c->sigma[2]) / 2, c->passes), c->passes);
    } else if (phase == 2) {
        /* The mid field on the half-resolution plane too (sigma 4 or more of its cells), less the half plane's
         * own spread. */
        sigma = rest(sigma_cells(p, c, c->sigma[1]), 300);
        blur2d(mid, scratch, mw2, mh2, box_radius(sigma / 2, c->passes), c->passes);
    } else if (phase == 3) {
        for (x = 0; x < q; ++x)
            far[x] = (u16)(((u64)mid[x] * c->weight[1] + (u64)far[x] * c->weight[2] + 32768) >> 16);
    } else if (phase == 4) {
        /* The cell mean and the bilinear spread add about 0.45 cell of blur (sigma) that the prototype's 1/8
         * near plane adds only half of: the near field's own sigma gives the difference back. */
        sigma = sigma_cells(p, c, c->sigma[0]);
        sigma = rest(sigma, 115) > 64 ? rest(sigma, 115) : 64;
        blur2d(plane, w->plane[P_GATE], mw, mh, box_radius(sigma, ends), ends);
    } else {
        u32 *line = w->accumulators;
        for (y = 0; y < mh; ++y) {
            u32 r0, r1, wy, c0, c1, wx;
            u16 *out = plane + y * mw;
            half_taps(y, mh2, &r0, &r1, &wy);
            /* The half plane's row: vertical taps once per row, horizontal per cell. */
            for (x = 0; x < mw2; ++x) line[x] = far[r0 * mw2 + x] * (256 - wy) + far[r1 * mw2 + x] * wy;
            for (x = 0; x < mw; ++x) {
                u32 v;
                half_taps(x, mw2, &c0, &c1, &wx);
                v = (u32)(((u64)out[x] * c->weight[0] + 32768) >> 16) +
                    ((line[c0] * (256 - wx) + line[c1] * wx + 32768) >> 16);
                out[x] = (u16)(v > 65535 ? 65535 : v);
            }
        }
    }
}

int x70_mist_blur(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 which)
{
    u32 mw, mh, i;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    if (which > 5) return EINVAL_RESULT;
    for (i = 0; i < BLUR_PHASES; ++i) blur_phase(p, t, w, mw, mh, which, i);
    return 0;
}

COLD

/* ---- 5. The light each cell adds, and this shot's veil. ---- */

/* Cell rows first..first+count-1: the light into planes 0 and 1; lit cells. */
static int light_rows(const struct x70_mist_tables *t, const struct x70_mist_workspace *w, u32 mw, u32 first,
    u32 count)
{
    const struct x70_mist_config *c = &t->config;
    u32 x, i, lit = 0;
    for (x = first * mw; x < (first + count) * mw; ++x) {
        u32 rgb[3], code, lum;
        s32 cb, cr;
        for (i = 0; i < 3; ++i) {
            u32 v = (c->highlights ? 0u : (u32)w->plane[P_BASE + i][x] << 2) +
                    ((u32)w->plane[P_EXT + i][x] << 5);   /* Q14, Q11 */
            rgb[i] = v > 65535 ? 65535 : v;
        }
        lum = LUM16(rgb[0], rgb[1], rgb[2]);
        code = encode(t, lum);
        if ((t->draft & 1u) && code > w->shot->hmax) w->shot->hmax = code;
        if (!code) {
            w->plane[0][x] = 128 << 8;
            w->plane[1][x] = 128;
            continue;
        }
        chroma_of(t, rgb, lum, &cb, &cr);
        cb = (s32)(((s64)cb * (s32)c->saturation) >> 17);
        cr = (s32)(((s64)cr * (s32)c->saturation) >> 17);
        cb = cb < -127 ? -127 : cb > 127 ? 127 : cb;
        cr = cr < -127 ? -127 : cr > 127 ? 127 : cr;
        w->plane[0][x] = (u16)(code | (u32)(cb + 128) << 8);
        w->plane[1][x] = (u16)(cr + 128);
        ++lit;
    }
    return (int)lit;
}

/* The shadows' light: veil x the image's mean luminance, plus the lift (in steps of 1/8192). */
static u32 shot_veil(const struct x70_mist_config *c, const struct x70_mist_shot *shot)
{
    u64 n = shot->samples ? shot->samples : 1;
    u32 mean = LUM((u32)(shot->image[0] / n), (u32)(shot->image[1] / n), (u32)(shot->image[2] / n));
    u32 veil = (u32)(((u64)mean * c->veil >> 16) + c->lift) & ~7u;
    return veil > 65535 ? 65535 : veil;
}

int x70_mist_light(const struct x70_mist_raster *p, struct x70_mist_tables *t, const struct x70_mist_workspace *w)
{
    u32 mw, mh, veil;
    int status = stage_ready(p, t, w, &mw, &mh), lit;
    if (status) return status;
    draft_light(t, p);
    lit = light_rows(t, w, mw, 0, mh);
    veil = shot_veil(&t->config, w->shot);
    if (veil != t->veil_built) {
        u32 k, he = (t->draft & 1u) ? w->shot->hmax + 2u : 256u;
        int all = t->ready == 2u;
        if (he > 256u) he = 256u;
        for (k = TABLE_BAND; k <= 256; k += TABLE_BAND) build_tables(t, veil, all, k, he);
    }
    return lit;
}

HOT

/* ---- 6. Compositing: every pixel, one row at a time. ---- */

/* The compositing context at the start of the accumulators (x70_mist_composite_begin): the row weights, the
 * pair weight step, the first pixels' weights, the dither rows (each repeated, no wrap within a tile), the
 * WARM tint by output luma sum, then one tile list per lane, each on its own cache lines (a core writes
 * only its own lane's). */
#define CTX_WEIGHTS 0u
#define CTX_STEP 64u
#define CTX_TILE 65u
#define CTX_FIRST 66u
#define CTX_SPAN 67u
#define CTX_TINTED 68u
#define CTX_DITHER 72u
#define CTX_TINT(r) (CTX_DITHER + 16u * (16u + (r)))
#define CTX_LANES(r) ((CTX_TINT(r) + 511u + 7u) & ~7u)
#define TILE_WORDS 11u
#define LANE_WORDS(mw) ((8u + TILE_WORDS * ((mw) + 1u) + 7u) & ~7u)
#define COMPOSITE_WORDS(r, mw) (CTX_LANES(r) + 2u * LANE_WORDS(mw))

/* A tile of one tile row: its light code at the row weight wy is h0 + hd wy (Q8 of Q8) at its first pixel's
 * cell center and g0 + gd wy more at the next one's; its light color (kb0 + kbd wy) >> 9 (Cb), Cr's alike;
 * the first pair's weight between the two, its pairs and its dither offset (bytes). */
struct tile { s32 h0, hd, g0, gd, kb0, kbd, kr0, krd; u32 w0, n, doff; };
/* One pixel row's: its weight between the tile row's two cell rows, the pair weight step, its dither row and
 * the WARM tint (0 for none). */
struct pairs_row { s32 wy, step; const u32 *drow, *tint; };

#if defined(__arm__)
/* mist_pairs.S: the pairs of `count` tiles in order from `row`, through look[]. */
void x70_mist_pairs(u32 *row, const struct tile *tile, u32 count, const unsigned char *look,
    const struct pairs_row *pr);
#else
/* Per tile: the first pair's light code (Q16, before the dither) and its step, the light color; per pair
 * each pixel's output luma at the pair's light code, the chroma scale and the light's own luma (its chroma)
 * at the pair's mean luma; with a tint (WARM), the gain's color (a chroma shift by the output lumas). The
 * model of mist_pairs.S. */
static void x70_mist_pairs(u32 *pp, const struct tile *tile, u32 count, const unsigned char *look,
    const struct pairs_row *pr)
{
    for (; count; --count, ++tile) {
        s32 h0 = tile->h0 + tile->hd * pr->wy, dh = tile->g0 + tile->gd * pr->wy;
        s32 h = (h0 << 8) + dh * (s32)tile->w0, kbp = (tile->kb0 + tile->kbd * pr->wy) >> 9;
        s32 krp = (tile->kr0 + tile->krd * pr->wy) >> 9;
        const u32 *dp = (const u32 *)((const unsigned char *)pr->drow + tile->doff);
        u32 *end = pp + tile->n;
        kbp = (s32)(short)(kbp & 0xffff); krp = (s32)(short)(krp & 0xffff);
        dh = dh * pr->step >> 8;
        while (pp < end) {
            u32 pixel = *pp, code = (u32)(h + (s32)*dp) >> 16, v0 = pixel & 255, v1 = (pixel >> 8) & 255;
            u32 ia = ((v0 + v1) >> 1) << 8 | code, o0 = look[v0 << 8 | code], o1 = look[v1 << 8 | code];
            s32 cs = look[65536 + ia], ad = look[131072 + ia], base = (128 - cs) << 7;    /* 128 << 7 - 128 cs */
            s32 cb = (s32)((pixel >> 16) & 255) * cs + ad * kbp + base, cr = (s32)(pixel >> 24) * cs + ad * krp + base;
            if (pr->tint) {
                u32 shift = pr->tint[o0 + o1];
                cb += (s32)(short)(shift & 0xffff);
                cr += (s32)(short)(shift >> 16);
            }
            *pp++ = o0 | o1 << 8 | clip8_q7(cb) << 16 | clip8_q7(cr) << 24;
            dp += 2;
            h += dh;
        }
    }
}
#endif

/* Pixel row y (raster row; `row` its first pair, in the raster or a copy) of the tile row ti it lies in: tile
 * tj spans pixels tj r - r/2 .. tj r + r/2 - 1, between the centers of cells tj - 1 and tj (clamped), rows
 * top .. top + r - 1 between those of cell rows ti - 1 and ti: its corners' light codes and the light color,
 * the middle of the row's (it varies slowly: blurred over cells). A lane keeps the tiles of its last tile row
 * (word 0: ti + 1, word 1: tiles). */
static void composite_row(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 mw, u32 mh, u32 *row, u32 y, u32 lane)
{
    const u32 *ctx = w->accumulators;
    u32 r = t->config.reduction, ti = (y + r / 2) / r, *cache = w->accumulators + CTX_LANES(r) + lane * LANE_WORDS(mw);
    s32 top = (s32)(ti * r) - (s32)(r / 2);
    struct tile *tile = (struct tile *)(cache + 8);
    struct pairs_row pr;
    if (cache[0] != ti + 1) {
        u32 y0 = ti ? ti - 1 : 0, y1 = ti < mh ? ti : mh - 1, tj, left = 0, count = 0;
        const u16 *l0 = w->plane[0] + y0 * mw, *l1 = w->plane[0] + y1 * mw, *k0 = w->plane[1] + y0 * mw;
        const u16 *k1 = w->plane[1] + y1 * mw;
        for (tj = 0; tj <= mw && left < p->width / 2; ++tj, ++count) {
            u32 c0 = tj ? tj - 1 : 0, c1 = tj < mw ? tj : mw - 1, n = tj ? r / 2 : r / 4;
            u32 a0 = l0[c0], a1 = l0[c1], b0 = l1[c0], b1 = l1[c1];
            s32 ha = (s32)(a0 & 255) << 8, hda = (s32)(b0 & 255) - (s32)(a0 & 255);
            s32 hb = (s32)(a1 & 255) << 8, hdb = (s32)(b1 & 255) - (s32)(a1 & 255);
            s32 kb = (s32)((a0 >> 8) + (a1 >> 8)) - 256, kbd = (s32)((b0 >> 8) + (b1 >> 8)) - 256 - kb;
            s32 kr = (s32)(k0[c0] + k0[c1]) - 256, krd = (s32)(k1[c0] + k1[c1]) - 256 - kr;
            struct tile *e = tile + count;
            if (n > p->width / 2 - left) n = p->width / 2 - left;
            e->h0 = ha; e->hd = hda; e->g0 = hb - ha; e->gd = hdb - hda;
            e->kb0 = (kb << 8) + 256; e->kbd = kbd; e->kr0 = (kr << 8) + 256; e->krd = krd;
            e->w0 = tj ? ctx[CTX_TILE] : ctx[CTX_FIRST];
            e->n = n;
            e->doff = ((2 * left) & 15) * 4;
            left += n;
        }
        cache[0] = ti + 1;
        cache[1] = count;
    }
    pr.wy = (s32)ctx[CTX_WEIGHTS + (u32)((s32)y - top)];
    pr.step = (s32)ctx[CTX_STEP];
    pr.drow = ctx + CTX_DITHER + (y & 15) * ctx[CTX_SPAN];
    pr.tint = ctx[CTX_TINTED] ? ctx + CTX_TINT(r) : 0;
    x70_mist_pairs(row, tile, cache[1], &t->look[0][0][0], &pr);
}

int x70_mist_composite_begin(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w)
{
    u32 mw, mh, r, i, span, *ctx;
    s32 ob, orr;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    if (t->ready == 2u) {
        struct x70_mist_tables *mt = (struct x70_mist_tables *)(void *)t;
        u32 k;
        for (k = TABLE_BAND; k <= 256; k += TABLE_BAND) build_tables(mt, 0, 1, k, 256);
    }
    r = t->config.reduction;
    if (w->accumulator_capacity < COMPOSITE_WORDS(r, mw)) return ENOMEM_RESULT;
    ctx = w->accumulators;
    for (i = 0; i < r; ++i)
        ctx[CTX_WEIGHTS + i] = (2 * i + 1) * 128 / r;      /* bilinear, Q8 weight of the next cell */
    ctx[CTX_STEP] = (512u << 8) / r;                       /* a pair's weight step (Q8 of Q8; r >= 4) */
    ctx[CTX_TILE] = ctx[CTX_WEIGHTS];                      /* a tile's first pixel */
    ctx[CTX_FIRST] = (r + 1) * 128 / r;                    /* tile 0 starts at the cell center */
    ctx[CTX_SPAN] = span = 16 + r;
    for (i = 0; i < 16 * span; ++i) ctx[CTX_DITHER + i] = t->dither[(i / span) * 16 + (i % span & 15)];
    ob = p->gray ? 0 : t->overall[0];
    orr = p->gray ? 0 : t->overall[1];
    if (ob < -4096 || ob > 4096 || orr < -4096 || orr > 4096) return EINVAL_RESULT;   /* 510 x / 64: 16 bits */
    ctx[CTX_TINTED] = ob || orr;
    ctx[CTX_LANES(r)] = ctx[CTX_LANES(r) + LANE_WORDS(mw)] = 0;     /* no lane has tiles yet */
    for (i = 0; i < 511; ++i)
        ctx[CTX_TINT(r) + i] = ((u32)(((s32)i * ob) >> 6) & 0xffff) | (u32)(((s32)i * orr) >> 6) << 16;
    return 0;
}

int x70_mist_composite_rows(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, unsigned char *rows, u32 count, u32 stride, u32 first, u32 lane)
{
    u32 mw, mh, y;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    if (lane > 1 || first > p->height || count > p->height - first) return EINVAL_RESULT;
    for (y = 0; y < count; ++y) composite_row(p, t, w, mw, mh, (u32 *)(rows + y * stride), first + y, lane);
    return 0;
}

int x70_mist_composite(const struct x70_mist_raster *p, const struct x70_mist_tables *t,
    const struct x70_mist_workspace *w, u32 first, u32 count)
{
    u32 mw, mh, r, ti;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    if (first > mh + 1 || count > mh + 1 - first) return EINVAL_RESULT;
    if ((status = x70_mist_composite_begin(p, t, w))) return status;
    r = t->config.reduction;
    for (ti = first; ti < first + count; ++ti) {
        s32 top = (s32)(ti * r) - (s32)(r / 2);
        u32 ys = top < 0 ? 0 : (u32)top, ye = top + (s32)r > (s32)p->height ? p->height : (u32)(top + (s32)r);
        if (ys < ye) (void)x70_mist_composite_rows(p, t, w, p->data + ys * p->stride, ye - ys, p->stride, ys, 0);
    }
    return 0;
}

COLD

/* ---- Resumable steps. ---- */

enum { STEP_EXTRACT, STEP_ANALYSE, STEP_SOURCE, STEP_BLUR, STEP_LIGHT, STEP_COMPOSITE, STEP_DONE };

int x70_mist_begin(const struct x70_mist_raster *p, const struct x70_mist_tables *t, const struct x70_mist_workspace *w)
{
    u32 mw, mh;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    w->shot->image[0] = w->shot->image[1] = w->shot->image[2] = 0;
    w->shot->samples = w->shot->active = w->shot->flags = w->shot->step = w->shot->cursor = w->shot->veil = 0;
    w->shot->lit = 0;
    w->shot->hmax = 0;
    return 0;
}

int x70_mist_step(const struct x70_mist_raster *p, struct x70_mist_tables *t, const struct x70_mist_workspace *w,
    u32 units)
{
    struct x70_mist_shot *shot;
    u32 mw, mh, end;
    int status = stage_ready(p, t, w, &mw, &mh);
    if (status) return status;
    shot = w->shot;
    for (; units && shot->step < STEP_DONE; --units) {
        u32 at = shot->cursor;
        switch (shot->step) {
        case STEP_EXTRACT: status = x70_mist_extract(p, t, w, at, 1); end = mh; break;
        case STEP_ANALYSE: analyse_phase(p, t, w, mw, mh, at); end = ANALYSE_PHASES; break;
        case STEP_SOURCE: status = x70_mist_source(p, t, w, at, 1); end = mh; break;
        case STEP_BLUR: blur_phase(p, t, w, mw, mh, at / BLUR_PHASES, at % BLUR_PHASES); end = 6 * BLUR_PHASES; break;
        case STEP_LIGHT:
            /* Cell rows, then (a new veil) the table rows it reaches, a band at a time. */
            if (at < mh) {
                if (at == 0) draft_light(t, p);
                shot->lit += light_rows(t, w, mw, at, 1);
            } else {
                if (at == mh) shot->veil = shot_veil(&t->config, shot);
                if (shot->veil != t->veil_built) {
                    u32 he = (t->draft & 1u) ? shot->hmax + 2u : 256u;
                    if (he > 256u) he = 256u;
                    build_tables(t, shot->veil, t->ready == 2u, (at - mh + 1) * TABLE_BAND, he);
                }
            }
            end = mh + 256 / TABLE_BAND;
            break;
        default: status = x70_mist_composite(p, t, w, at, 1); end = mh + 1; break;
        }
        if (status) return status;
        if (++shot->cursor == end) { shot->cursor = 0; ++shot->step; }
    }
    return shot->step < STEP_DONE;
}

int x70_mist_until_composite(const struct x70_mist_raster *p, struct x70_mist_tables *t,
    const struct x70_mist_workspace *w)
{
    int status = x70_mist_begin(p, t, w);
    while (!status && w->shot->step < STEP_COMPOSITE)
        status = x70_mist_step(p, t, w, 1) < 0 ? EINVAL_RESULT : 0;
    return status ? status : x70_mist_composite_begin(p, t, w);
}

int x70_mist_process(const struct x70_mist_raster *p, struct x70_mist_tables *t, const struct x70_mist_workspace *w)
{
    int status = x70_mist_begin(p, t, w);
    if (status) return status;
    do status = x70_mist_step(p, t, w, 65535); while (status > 0);
    return status;
}

HOT
