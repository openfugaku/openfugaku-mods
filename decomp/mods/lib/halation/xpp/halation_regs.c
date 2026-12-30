/* lib/halation's X-Processor Pro body (lib.json "xpp"): the shared sources, compiled with core registers
 * only. The pass (lib/still-passes/xpp) runs extraction, mask and compositing on the still JPEG begin
 * handler's task (lib/still-passes/xpp), whose VFP/NEON context is unknown; the X-Processor Pro mod profile
 * allows NEON (-mfpu=neon-vfpv4), which GCC 13's -O2 vectorizer would otherwise use. Same integer
 * arithmetic as the X70 build (no source line differs).
 */
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing")      /* lib.json "flags" (XPP builds apply only the fixed list) */
/* No memset/memcpy calls for zeroing loops: lib/libc is built with NEON allowed and its memset uses it. */
#pragma GCC optimize("no-tree-loop-distribute-patterns")
/* halation.c keeps clip8 for its portable C tile; the ARM build uses pairs.S's x70_halo_tile instead. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../halation.c"
#include "../setting.c"

/* ---- x70_halo_extract by rows, for lib/still-passes/xpp's fused walk (light.c): rows come in increasing
 * contiguous ranges from 0 to height; each cell row's sums are cleared at its first row, every other row
 * from it is summed (extract_row.S and the same C edge loop), and its two planes' entries are written when
 * its last row has been given. The same sums in the same order as x70_halo_extract, so the same planes.
 * The caller validated the raster, tables, workspace and accumulators (x70_halo_extract with count 0). ---- */
void xpp_halo_extract_rows(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 first, u32 end, u32 *accumulators)
{
    u32 mw, mh, r, full, full_cells, bx, y;
    u32 *sum_e = accumulators, *sum_b;
    if (x70_halo_cells(p, t, &mw, &mh)) return;
    sum_b = accumulators + mw;
    r = t->config.reduction;
    full = 2 * shift_of(r) - 1;                             /* log2(r * r / 2) */
    full_cells = p->width / r;
    for (y = first; y < end && y < p->height; ++y) {
        u32 by = y / r, y0 = by * r, y_end = y0 + r > p->height ? p->height : y0 + r;
        if (y == y0)
            for (bx = 0; bx < mw; ++bx) sum_e[bx] = sum_b[bx] = 0;
        if (!((y - y0) & 1)) {
            const u32 *row = (const u32 *)(p->data + y * p->stride);
            x70_halo_extract_row(row, sum_e, sum_b, full_cells, r >> 1, t->extract);
            for (bx = full_cells; bx < mw; ++bx) {
                u32 x_end = bx * r + r > p->width ? p->width : bx * r + r, sum = 0;
#if FM_HALATION_EVEN
                sum = cell_sum(row + (bx * r >> 1), (x_end - bx * r) >> 1, t->extract);
#else
                for (u32 x = bx * r; x < x_end; x += 2) {
                    u32 pixel = row[x >> 1];
                    u32 cb = (pixel >> 16) & 255, cr = pixel >> 24;
                    u32 a = cb > 128 ? cb - 128 : 128 - cb;
                    u32 b = cr > 128 ? cr - 128 : 128 - cr;
                    u32 weight = 256 - 2 * (a > b ? a : b);
                    u32 v0 = t->extract[pixel & 255], v1 = t->extract[(pixel >> 8) & 255];
                    if (weight < 64) weight = 64;
                    sum += (((v0 >> 16) * weight) >> 8) << 16 | (v0 & 65535);
                    sum += (((v1 >> 16) * weight) >> 8) << 16 | (v1 & 65535);
                }
#endif
                sum_e[bx] += sum >> 16;
                sum_b[bx] += sum & 0xffff;
            }
        }
        if (y + 1 == y_end) {
            u32 sample_rows = (y_end - y0 + 1) >> 1;
            for (bx = 0; bx < mw; ++bx) {
                u32 columns = bx * r + r > p->width ? p->width - bx * r : r, n = sample_rows * columns;
                u32 at = by * mw + bx;
                if (n == (1u << full)) {
                    w->plane[0][at] = (u16)((sum_e[bx] << EXCESS_BITS) >> full);
                    w->plane[1][at] = (u16)((sum_b[bx] << 8) >> full);
                } else {
                    w->plane[0][at] = (u16)((sum_e[bx] << EXCESS_BITS) / n);
                    w->plane[1][at] = (u16)((sum_b[bx] << 8) / n);
                }
            }
        }
    }
}

/* ---- The mask in X70_HALO_MASK_STEPS bounded steps (the X-Processor Pro chain's time slice). Same arithmetic as x70_halo_mask; kept here so the shared halation.c stays identical to the X70 lib. ---- */
#include "xpp_halation.h"
/* The mask in X70_HALO_MASK_STEPS steps, in order, each a bounded share of the work (a caller that must
 * yield between them calls x70_halo_mask_step; x70_halo_mask runs them all). Same stages, same order, same
 * arithmetic as one call: the planes are identical. */
int x70_halo_mask_step(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, unsigned int step)
{
    const struct x70_halo_config *c;
#if FM_HALATION_EVEN
    u32 mw, mh, x, lit = 0, scale;
#else
    u32 mw, mh, x, y, R, D, lit = 0, interior, scale;
#endif
    u16 *source, *bright, *horizontal, *light;
    int status = x70_halo_cells(p, t, &mw, &mh);
    if (status) return status;
    if ((status = workspace_valid(p, t, w, mw * mh, mw))) return status;
    if (step >= X70_HALO_MASK_STEPS) return EINVAL_RESULT;
    c = &t->config;
    scale = c->scale ? c->scale : 256;
    source = w->plane[0]; bright = w->plane[1]; horizontal = w->plane[2]; light = w->plane[3];
#if !FM_HALATION_EVEN
    R = scaled_cells(c->ring, scale);
    D = scaled_cells(c->dark_radius, scale);
    interior = reciprocal(2 * D + 1);
#endif
    switch (step) {
#if FM_HALATION_EVEN
    case 0: even_source(p, t, w, mw, mh); return 0;
    case 1: case 2: case 3: return 0;
#else
    case 0:
    /* Pooled source, and in-frame horizontal means of linear luma over D
     * cells (Q8 extra bits). */
    for (y = 0; y < mh; ++y) {
        u16 *e = source + y * mw;
        const u16 *b = bright + y * mw;
        u16 *h = horizontal + y * mw;
        u32 sum = 0;
        for (x = 0; x < mw; ++x) e[x] = t->pool[e[x] >> 8];
        for (x = 0; x < D && x < mw; ++x) sum += b[x] >> 8;
        for (x = 0; x < mw; ++x) {
            if (x + D < mw) sum += b[x + D] >> 8;
            h[x] = (u16)((sum * (x >= D && x + D < mw ? interior : reciprocal(valid_count(x, D, mw)))) >> 8);
            if (x >= D) sum -= b[x - D] >> 8;
        }
    }
    return 0;
    case 1:
    /* Vertical means: each cell's area brightness, the in-frame mean over
     * (2D+1)^2 cells (plane 3), so small dark details on a bright surface
     * do not count as a dark surround. */
    for (x = 0; x < mw; ++x) w->columns[x] = 0;
    for (y = 0; y < D && y < mh; ++y)
        for (x = 0; x < mw; ++x) w->columns[x] += horizontal[y * mw + x];
    for (y = 0; y < mh; ++y) {
        u32 ry = y >= D && y + D < mh ? interior : reciprocal(valid_count(y, D, mh));
        for (x = 0; x < mw; ++x) {
            u32 mean;
            if (y + D < mh) w->columns[x] += horizontal[(y + D) * mw + x];
            mean = (u32)(((u64)w->columns[x] * ry) >> 24);
            light[y * mw + x] = (u16)(mean > 255 ? 255 : mean);
            if (y >= D) w->columns[x] -= horizontal[(y - D) * mw + x];
        }
    }
    return 0;
    case 2:
    /* Surround: the darkest area within R cells (row minima into plane 2,
     * then column minima). A source glows by how dark the dark side of its
     * boundary is: point lights and the edges of windows or a flashlight's
     * hot spot against darker surroundings, not the interior of a large
     * clipped area or a bright surface among bright ones. */
    for (y = 0; y < mh; ++y) {
        const u16 *a = light + y * mw;
        u16 *h = horizontal + y * mw;
        for (x = 0; x < mw; ++x) {
            u32 k = x > R ? x - R : 0, end = x + R < mw ? x + R : mw - 1, m = 255;
            for (; k <= end; ++k)
                if (a[k] < m) m = a[k];
            h[x] = (u16)m;
        }
    }
    return 0;
    case 3:
    for (y = 0; y < mh; ++y) {
        u32 k0 = y > R ? y - R : 0, k1 = y + R < mh ? y + R : mh - 1;
        u16 *e = source + y * mw;
        for (x = 0; x < mw; ++x) {
            u32 k, m = 255;
            for (k = k0; k <= k1; ++k)
                if (horizontal[k * mw + x] < m) m = horizontal[k * mw + x];
            e[x] = (u16)((e[x] * (u32)t->weight[m] + 32768) >> 16);
        }
    }
    return 0;
#endif
    case 4:
    /* Denoise the reduced source before spreading. Dark-surround weights
     * already use area means; no full-resolution noise enters those weights. */
    box_q8(source, source, horizontal, mw, mh, mw, scale, w->columns);
    return 0;
    /* Spreads (four boxes each): red -> plane 1, halo -> plane 3, core -> plane 0 (temporary 2). */
    case 5: box_q8(source, bright, horizontal, mw, mh, mw, spread_q8(c->red_radius, scale, c->spread), w->columns); return 0;
    case 6: case 7: case 8: box_q8(bright, bright, horizontal, mw, mh, mw, spread_q8(c->red_radius, scale, c->spread), w->columns); return 0;
    case 9: box_q8(source, light, horizontal, mw, mh, mw, spread_q8(c->halo_radius, scale, c->spread), w->columns); return 0;
    case 10: case 11: case 12: box_q8(light, light, horizontal, mw, mh, mw, spread_q8(c->halo_radius, scale, c->spread), w->columns); return 0;
    case 13: case 14: case 15: case 16: box_q8(source, source, horizontal, mw, mh, mw, spread_q8(c->core_radius, scale, c->spread), w->columns); return 0;
    default:
    break;
    }
    for (x = 0; x < mw * mh; ++x) {
        u32 cp = (source[x] * c->core_weight) >> 8;
        u32 hp = (light[x] * c->halo_weight + bright[x] * c->red_weight) >> 8;
        hp = broad_light(hp);                       /* the narrow core stays as it is */
        u32 total = cp + hp, code, tint;
        u32 raw = (total * c->gain) >> 8;
        u32 ly = raw ? (u32)((u64)raw * raw / (raw + c->floor)) : 0;
        if (!ly) { horizontal[x] = 0; continue; }
        if (ly > 65535) ly = 65535;
        code = encode(t->linear, (u32)ly);
#if FM_HALATION_EVEN
        if (code < c->min_code) code = 0;
#endif
        if (!code) { horizontal[x] = 0; continue; }
        tint = (hp * X70_HALO_TINT_STEPS + total / 2) / total;
        horizontal[x] = (u16)(code | tint << 8);
        lit += code != 0;
    }
    return (int)lit;
}

/* ---- The library's own light, as a light (x70_halation_light.h): x70_halo_setting_config's three colors and sizes
 * (SOURCE and ULTRA take their nearest look there), extraction by rows and the mask in X70_HALO_MASK_STEPS steps.
 * It keeps no state of its own. ---- */
#include "x70_halation_light.h"
#include "x70_halation_setting.h"
_Static_assert(X70_HALO_MASK_STEPS < 256u, "mask steps");

static int own_prepare(struct x70_halo_tables *t, u32 strength, u32 color, u32 size, u32 width)
{
    struct x70_halo_config config;
    return x70_halo_setting_config(strength, color, size, width, &config) ? EINVAL_RESULT : x70_halo_prepare(&config, t);
}
static int own_begin(u32 *state, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                     const struct x70_halo_workspace *w, u32 strength, u32 color, u32 size, u32 *accumulators)
{
    (void)state; (void)strength; (void)color; (void)size;
    return x70_halo_extract(p, t, w, 0, 0, accumulators);
}
static void own_rows(const u32 *state, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                     const struct x70_halo_workspace *w, u32 first, u32 end, u32 *accumulators)
{
    (void)state;
    xpp_halo_extract_rows(p, t, w, first, end, accumulators);
}
static int own_mask(const u32 *state, const struct x70_halo_raster *p, const struct x70_halo_tables *t,
                    const struct x70_halo_workspace *w, u32 step)
{
    (void)state;
    return x70_halo_mask_step(p, t, w, step);
}
const struct x70_halo_light x70_halo_light_own = {
    own_prepare, own_begin, own_rows, own_mask, 0, X70_HALO_MASK_STEPS, 0, 0, X70_HALO_COLORS, X70_HALO_SIZES,
};
