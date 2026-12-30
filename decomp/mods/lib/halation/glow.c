/* The glow light (x70_halation_glow.h): where the light comes from, how far it spreads and its color. lib/halation's
 * compositor then adds it to the picture (cubic spline between cells, dithered). Tuned on the X-Pro3 2.00, the only
 * body that selects it so far, at 24-pixel cells on its 6240-pixel frame.
 *
 * COLOR is a look: WARM a ring and a wide halo, NEUTRAL a white mist, RED a sharp ring, SOURCE each light's own color
 * from a lower threshold, so colored lights that do not clip glow too. Two lobes, both from the light over a threshold:
 *   ring: the square root of each cell's mean (24-pixel cells at size L), blurred;
 *   halo: the square root of each 2 x 2 cells' mean, blurred wide.
 * A larger SIZE spreads the same light thinner, so the halo gains by the growth of its area over the look's
 * reference and the ring by the growth of its width: a small light's glow reaches further at about the same
 * brightness. */
#include "x70_halation_glow.h"
#include "x70_halation_light.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

typedef unsigned int u32;
typedef unsigned short u16;

/* From START to white a sample's light rises as the square of the way, so the glow has no abrupt start. The grades
 * scale the finished glow, after its soft limit, so their ratio is the same at every distance from a light. */
enum { START = 185, CORE = 44, HALO = 48, RAMP = 1000,
       LIMIT = 4080, KNEE = 2720,               /* the light levels off towards LIMIT, at half of it from KNEE */
       BRIGHTEST = 225 };                       /* luma added at most: the compositor's spline needs room up to 255 */
static const u16 strength[X70_HALO_GLOW_GRADES] = {140, 280, 400};                                      /* Q8 */

/* ring, halo: box radii by SIZE, Q8 cells (three passes); ring_ref, halo_ref: the radii the gains are for;
 * drop lowers the start; ky: Q10 luma of the light; cb, cr: the color, Q8 per luma added. */
struct style { u16 ring[X70_HALO_ALL_SIZES], halo[X70_HALO_ALL_SIZES], ring_ref, halo_ref, ring_gain, halo_gain, ky, drop; short cb, cr; };
static const struct style styles[X70_HALO_ALL_COLORS] = {
    { {168, 255, 385, 522}, {621, 850, 1250, 1654}, 205, 757, 260, 64, 460, 0, -128, 217 },   /* WARM */
    { {168, 255, 385, 522}, {467, 640, 920, 1214}, 205, 569, 200, 170, 640, 0, 0, 0 },        /* NEUTRAL */
    { {144, 175, 260, 426}, {398, 700, 1080, 1480}, 205, 569, 520, 32, 330, 0, -144, 341 },    /* RED */
    { {205, 280, 390, 522}, {757, 940, 1230, 1654}, 205, 757, 260, 64, 460, 10, 0, 0 },       /* SOURCE */
};
enum { SOURCE_CELLS = 4,                       /* SOURCE's color grid: cells a side */
       SOURCE_BELOW = 4,                       /* its color is read this far under the threshold */
       SOURCE_SATURATION = 12,                 /* |Cb| + |Cr| a light needs for its full color */
       SOURCE_GAIN = 854 };                    /* Q8 per luma added, at SOURCE's ky */
enum { PLANE_COLOR = 3 };

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static u32 root(u32 v)
{
    u32 r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    for (; b; b >>= 2)
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
    return r;
}

/* A sample's brightest channel, so a saturated light counts before it clips (pure blue is luma 29). */
static inline int brightest(u32 p, int below)
{
    const int y0 = (int)(p & 255), y1 = (int)(p >> 8 & 255), y = y0 > y1 ? y0 : y1;
    const int cb = (int)(p >> 16 & 255) - 128, cr = (int)(p >> 24) - 128;
    int d, t, g;
    if (y + 2 * ((cb < 0 ? -cb : cb) + (cr < 0 ? -cr : cr)) <= below) return 0;
    d = (454 * cb) >> 8; t = (359 * cr) >> 8; g = (-88 * cb - 183 * cr) >> 8;
    if (t > d) d = t;
    if (g > d) d = g;
    d = d > 0 ? y + d : y;
    return d > 255 ? 255 : d;
}

int x70_halo_glow_prepare(struct x70_halo_tables *t)
{
    u32 y, c;
    t->ready = 0;
    for (y = 0; y < 256; ++y)
        for (c = 0; c < 256; ++c)
            t->add[y][c] = (unsigned char)(c * (255u - y) >> 8);        /* light goes into the pixel's headroom */
    t->config.scale = t->config.spread = 0;
    t->config.reduction = 24;
    t->config.tint = X70_HALO_TINT_CELLS;
    t->ready = 1;
    return 0;
}

int x70_halo_glow_begin(struct x70_halo_glow *s, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                 const struct x70_halo_workspace *w, u32 chosen, u32 color, u32 size)
{
    const u32 grade = chosen > X70_HALO_GLOW_GRADES ? X70_HALO_GLOW_GRADES - 1u : chosen - 1u;
    u32 i, n;
    if (!chosen || x70_halo_cells(p, t, &s->columns, &s->rows)) return -22;
    n = s->columns * s->rows;
    if (n > w->cells || s->columns > w->column_capacity || color >= X70_HALO_ALL_COLORS || size >= X70_HALO_ALL_SIZES)
        return -22;
    s->cell = t->config.reduction;
    s->grade = grade; s->color = color; s->size = size;
    s->threshold = START - styles[color].drop;
    for (i = 0; i < 256u; ++i) {
        const int d = (int)i - s->threshold, band = 255 - s->threshold;
        u32 q = d <= 0 ? 0 : d >= band ? 1024u : (u32)(d * 1024 / band);
        q = q * q >> 10;
        s->ramp[i] = (u16)((q * q * (RAMP / 8u) + (1u << 16)) >> 17);
    }
    for (i = 0; i < n; ++i) w->plane[0][i] = 0;
    if (color == X70_HALO_SOURCE)
        for (i = 0; i < n; ++i) w->plane[PLANE_COLOR][i] = 0;
    return 0;
}

/* SOURCE: the light over a lower threshold, its color weighted by its saturation (a light that clips white in its
 * middle still gives the color of its rim): per 4 x 4 cells the sums of weight, weight x saturation and weight x
 * saturation x Cb, Cr, 32-bit, kept in the color plane until the mask. */
struct tally { int cb, cr; u32 saturated, weight; };
static struct tally *tallies(const struct x70_halo_workspace *w) { return (struct tally *)(void *)w->plane[PLANE_COLOR]; }

void x70_halo_glow_rows(const struct x70_halo_glow *s, const struct x70_halo_raster *p, const struct x70_halo_workspace *w,
                 u32 first, u32 end)
{
    const int low = s->threshold - SOURCE_BELOW;
    u32 y, bx;
    for (y = ((first + 1u) & ~3u) + 2u; y < end; y += 4) {                /* rows 2, 6, 10 ..: every other pair */
        const u32 *row;
        u16 *sums = w->plane[0] + y / s->cell * s->columns;
        row = (const u32 *)(const void *)(p->data + y * p->stride);
        for (bx = 0; bx < s->columns; ++bx) {
            u32 x = bx * s->cell / 2u, stop = x + s->cell / 2u, e = 0;
            if (stop > p->width / 2u) stop = p->width / 2u;
            if (s->color != X70_HALO_SOURCE)
                for (; x < stop; x += 2) {
                    const u32 v = row[x];
                    int l = (int)(v & 255) > (int)(v >> 8 & 255) ? (int)(v & 255) : (int)(v >> 8 & 255);
                    e += s->ramp[l];
                }
            else {
                struct tally *c = tallies(w) + y / (s->cell * SOURCE_CELLS) * ((s->columns + SOURCE_CELLS - 1u) / SOURCE_CELLS)
                                  + bx / SOURCE_CELLS;
                for (; x < stop; x += 2) {
                    const u32 v = row[x];
                    int l = brightest(v, low);
                    if (l <= low) continue;
                    {
                        const int cb = (int)(v >> 16 & 255) - 128, cr = (int)(v >> 24) - 128;
                        const u32 weight = (u32)(l - low), sat = (u32)((cb < 0 ? -cb : cb) + (cr < 0 ? -cr : cr)),
                                  ws = weight * sat >> 3;
                        c->weight += weight; c->saturated += ws;
                        c->cb += (int)ws * cb; c->cr += (int)ws * cr;
                    }
                    e += s->ramp[l];
                }
            }
            sums[bx] = (u16)(sums[bx] + e);                             /* at most 8 x 8 samples x RAMP */
        }
    }
}

/* One box blur (a lobe takes three) of radius q8 / 256 cells, edges held, in place: the inner 2 r + 1 taps whole, the next ones by the
 * fraction. `line` holds one row or column. */
static void blur_line(u16 *m, u32 n, u32 step, u32 q8, u32 *line)
{
    const int r = (int)(q8 >> 8), f = (int)(q8 & 255), last = (int)n - 1;
    const u32 inverse = (1u << 24) / (u32)(256 * (2 * r + 1) + 2 * f);  /* Q16 of 1 / width */
    u32 sum = 0;
    int k;
    for (k = 0; k <= last; ++k) line[k] = m[(u32)k * step];
    for (k = -r; k <= r; ++k) sum += line[clamp(k, 0, last)];
    for (k = 0; k <= last; ++k) {
        const u32 ends = line[clamp(k - r - 1, 0, last)] + line[clamp(k + r + 1, 0, last)];
        m[(u32)k * step] = (u16)((((sum << 4) + (ends * (u32)f >> 4)) * (unsigned long long)inverse + (1u << 19)) >> 20);
        sum += line[clamp(k + r + 1, 0, last)];
        sum -= line[clamp(k - r, 0, last)];
    }
}
static void blur(u16 *m, u32 w, u32 h, u32 q8, u32 *line)
{
    u32 i;
    for (i = 0; i < h; ++i) blur_line(m + i * w, w, 1, q8, line);
    for (i = 0; i < w; ++i) blur_line(m + i, h, w, q8, line);
}

/* m (w x h, each entry covering `scale` cells a side) at cell (x, y)'s centre, bilinear, edges held. */
static int sample(const u16 *m, u32 w, u32 h, u32 scale, u32 x, u32 y)
{
    const int fx = (int)((2u * x + 1u) * 128u / scale) - 128, fy = (int)((2u * y + 1u) * 128u / scale) - 128;
    const int i = fx >> 8, j = fy >> 8, a = fx & 255, b = fy & 255;
    const u16 *r0 = m + (u32)clamp(j, 0, (int)h - 1) * w, *r1 = m + (u32)clamp(j + 1, 0, (int)h - 1) * w;
    const int i0 = clamp(i, 0, (int)w - 1), i1 = clamp(i + 1, 0, (int)w - 1);
    return (((r0[i0] * (256 - a) + r0[i1] * a) >> 4) * (256 - b) + ((r1[i0] * (256 - a) + r1[i1] * a) >> 4) * b) >> 12;
}

/* The mean of a cell's samples as a share of RAMP, 0..4096, and its square root. */
static u32 pooled(u32 sum, u32 samples)
{
    u32 v = sum * 4096u / (samples * RAMP);
    return root((v > 4096u ? 4096u : v) << 12);
}

/* The planes from here on: 0 ring (cells), 1 halo (2 x 2 cells), 2 the light, 3 SOURCE's sums, then its colors. */
int x70_halo_glow_mask(const struct x70_halo_glow *s, const struct x70_halo_workspace *w, u32 step)
{
    const struct style *st = &styles[s->color];
    const u32 cw = s->columns, ch = s->rows, hw = (cw + 1u) / 2u, hh = (ch + 1u) / 2u;
    const u32 samples = s->cell / 4u * (s->cell / 4u);
    u16 *ring = w->plane[0], *halo = w->plane[1], *light = w->plane[2];
    u32 x, y, i, lit = 0;
    if (!step) {                                                        /* both lobes' sources */
        for (y = 0; y < hh; ++y)
            for (x = 0; x < hw; ++x) {
                const u32 at = 2u * y * cw + 2u * x, right = 2u * x + 1u < cw, down = 2u * y + 1u < ch ? cw : 0;
                u32 sum = ring[at] + (right ? ring[at + 1u] : 0u);
                if (down) sum += ring[at + down] + (right ? ring[at + down + 1u] : 0u);
                halo[y * hw + x] = (u16)pooled(sum, 4u * samples);
                lit |= sum;
            }
        if (!lit) return 0;
        for (i = 0; i < cw * ch; ++i) ring[i] = ring[i] ? (u16)pooled(ring[i], samples) : 0;
        return 1;
    }
    if (step < 4u) { blur(halo, hw, hh, st->halo[s->size], w->columns); return 1; }
    if (step < 7u) { blur(ring, cw, ch, st->ring[s->size], w->columns); return 1; }
    {
        const u32 h0 = 2u * st->halo_ref + 256u, h1 = 2u * st->halo[s->size] + 256u, r0 = 2u * st->ring_ref + 256u,
                  r1 = 2u * st->ring[s->size] + 256u;
        const u32 hg = (u32)HALO * st->halo_gain * (((h1 << 8) / h0 * ((h1 << 8) / h0)) >> 8) >> 8;
        const u32 rg = (u32)CORE * st->ring_gain * ((r1 << 8) / r0) >> 8;
        for (y = 0; y < ch; ++y)
            for (x = 0; x < cw; ++x) {
                u32 v = ((u32)sample(halo, hw, hh, 2, x, y) * hg >> 12) + (ring[y * cw + x] * rg >> 12);
                v = LIMIT * v / (v + KNEE) * strength[s->grade] >> 8;
                v = (v * st->ky + (1u << 13)) >> 14;
                if (v > BRIGHTEST) v = BRIGHTEST;
                light[y * cw + x] = (u16)v;
                if (v) ++lit;
            }
    }
    if (s->color != X70_HALO_SOURCE) {
        for (i = 0; i < cw * ch; ++i) { w->plane[1][i] = (u16)st->cb; w->plane[3][i] = (u16)st->cr; }
        return (int)lit;
    }
    {
        /* Color x weight and the weight, blurred, then divided; ring and halo are used up, so plane 0 holds them. */
        const u32 sw = (cw + SOURCE_CELLS - 1u) / SOURCE_CELLS, sh = (ch + SOURCE_CELLS - 1u) / SOURCE_CELLS, n = sw * sh;
        const u32 q8 = s->size == 3u ? 435u : s->size == 2u ? 300u : 205u;
        u16 *pb = w->plane[0], *pr = pb + n, *pw = pr + n;
        const struct tally *c = tallies(w);
        for (i = 0; i < n; ++i, ++c) {
            const u32 full = c->weight * SOURCE_SATURATION >> 3, den = c->saturated > full ? c->saturated : full;
            const int n0 = (int)(c->weight >= 4096u ? 32767u : c->weight * 8u);
            pb[i] = (u16)(32768 + (den ? c->cb / (int)den : 0) * n0 / 128);
            pr[i] = (u16)(32768 + (den ? c->cr / (int)den : 0) * n0 / 128);
            pw[i] = (u16)n0;
        }
        for (i = 0; i < 3u; ++i) { blur(pb, sw, sh, q8, w->columns); blur(pr, sw, sh, q8, w->columns); blur(pw, sw, sh, q8, w->columns); }
        for (i = 0; i < n; ++i) {
            const int d = pw[i];
            pb[i] = (u16)(32768 + clamp(d ? ((int)pb[i] - 32768) * 128 / d * SOURCE_GAIN >> 8 : 0, -334, 334) * 64);
            pr[i] = (u16)(32768 + clamp(d ? ((int)pr[i] - 32768) * 128 / d * SOURCE_GAIN >> 8 : 0, -334, 334) * 64);
        }
        for (y = 0; y < ch; ++y)
            for (x = 0; x < cw; ++x) {
                w->plane[1][y * cw + x] = (u16)((sample(pb, sw, sh, SOURCE_CELLS, x, y) - 32768) >> 6);
                w->plane[3][y * cw + x] = (u16)((sample(pr, sw, sh, SOURCE_CELLS, x, y) - 32768) >> 6);
            }
    }
    return (int)lit;
}

/* ---- As a light (x70_halation_light.h). ---- */
_Static_assert(sizeof(struct x70_halo_glow) <= X70_HALO_GLOW_STATE_WORDS * sizeof(unsigned int), "light state");
_Static_assert(X70_HALO_GLOW_MASK_STEPS < 256u, "mask steps");

static int light_prepare(struct x70_halo_tables *t, u32 strength, u32 color, u32 size, u32 width)
{
    (void)strength; (void)color; (void)size; (void)width;
    return x70_halo_glow_prepare(t);
}
static int light_begin(u32 *state, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                       const struct x70_halo_workspace *w, u32 strength, u32 color, u32 size, u32 *accumulators)
{
    (void)accumulators;
    return x70_halo_glow_begin((struct x70_halo_glow *)(void *)state, p, t, w, strength, color, size);
}
static void light_rows(const u32 *state, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                       const struct x70_halo_workspace *w, u32 first, u32 end, u32 *accumulators)
{
    (void)t; (void)accumulators;
    x70_halo_glow_rows((const struct x70_halo_glow *)(const void *)state, p, w, first, end);
}
static int light_mask(const u32 *state, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                      const struct x70_halo_workspace *w, u32 step)
{
    (void)p; (void)t;
    return x70_halo_glow_mask((const struct x70_halo_glow *)(const void *)state, w, step);
}
const struct x70_halo_light x70_halo_light_glow = {
    light_prepare, light_begin, light_rows, light_mask, X70_HALO_GLOW_STATE_WORDS, X70_HALO_GLOW_MASK_STEPS, 1, 1,
    X70_HALO_ALL_COLORS, X70_HALO_ALL_SIZES,
};
