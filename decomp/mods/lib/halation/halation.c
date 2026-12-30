/* Light-source halation (x70_halation.h). Definitions mirror the NumPy
 * model in tests/oracle.py; compiled pixels equal the model's exactly. */
#include "x70_halation.h"
#include "fm_color.h"
#include "curves.h"

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned long long u64;
typedef __UINTPTR_TYPE__ address;
typedef long long s64;

#define EINVAL_RESULT (-22)
#if FM_HALATION_EVEN
#define EXCESS_BITS 6u                  /* the excess plane's fraction: 1023 << 6 fits */
#define CLIP_START 240u                 /* a sample's code from which it starts to count as clipped white, ... */
#define CLIP_END 252u                   /* ... and at which it wholly does */
/* How strongly a LARGE light glows (a neon tube, a big window): the most light one of its cells gives, Q8 of a lamp's.
 * This one line sets it; lamps stay as they are, and sizes between go down to it gently. 75 is the chosen look, 50 is
 * softer, 256 no limit. */
#ifndef LARGE_LIGHT
#define LARGE_LIGHT 75u
#endif
#else
#define EXCESS_BITS 8u
#endif
#define NOINLINE __attribute__((noinline))
#if defined(__arm__) && !defined(__clang__)
#define SMALL __attribute__((optimize("Os")))   /* set-up code: the camera build favors size */
#else
#define SMALL
#endif
#define ENOMEM_RESULT (-12)

static int overlap(address a, u32 an, address b, u32 bn) { return a < b + bn && b < a + an; }

#if FM_HALATION_EVEN
#include "extract_cell.h"
#endif

/* extract_row.S */
void x70_halo_extract_row(const u32 *row, u32 *sum_e, u32 *sum_b, u32 cells, u32 words, const u32 *table);

/* Nearest code: the largest code whose lower midpoint (code - 0.5) is <= v. */
static u32 encode(const u16 *linear, u32 v)
{
    u32 low = 0, high = 255;
    while (low < high) {
        u32 code = (low + high + 1) >> 1;
        if (linear[2 * code - 1] <= v) low = code; else high = code - 1;
    }
    return low;
}

/* Linear basis colors, Q8 (tests/oracle.py CORE_COLOR, RED_COLOR): the core
 * is orange, the outer halo red; film's red layer lies nearest the base. */
static const u32 core_color[3] = {256, 108, 26}, red_color[3] = {256, 26, 0};

/* RED has less green in both lobes; WARM bases stay byte-for-byte unchanged. */
static const u32 red_core_color[3] = {256, 26, 0}, red_outer_color[3] = {256, 0, 0};

static int config_valid(const struct x70_halo_config *c)
{
    return c->threshold >= 128 && c->threshold <= 250 && c->pool >= 16 && c->pool <= 256 &&
        c->ring >= 1 && c->ring <= 64 && c->surround_dark < c->surround_bright && c->surround_bright <= 255 &&
        c->core_radius >= 1 && c->core_radius <= 16 && c->halo_radius >= 1 && c->halo_radius <= 16 &&
        c->red_radius >= 1 && c->red_radius <= 16 && c->core_weight <= 1024 && c->halo_weight <= 1024 &&
        c->red_weight <= 1024 && c->gain <= 1024 && c->floor <= 65535 && c->tint <= X70_HALO_TINT_RED &&
        c->reduction >= 4 && c->reduction <= 64 && !(c->reduction & 3) &&
        c->dark_radius >= 1 && c->dark_radius <= 16 && (!c->scale || (c->scale >= 64 && c->scale <= 512)) &&
        (!c->spread || (c->spread >= 64 && c->spread <= 256)) && c->min_code <= 255 && c->half <= 1;
}

static int prepare_valid(const struct x70_halo_config *c, const struct x70_halo_tables *t)
{
    return c && t && !(((address)c | (address)t) & 3) && (address)t <= ~(address)0 - sizeof(*t) &&
        !overlap((address)c, sizeof(*c), (address)t, sizeof(*t)) && config_valid(c);
}

/* sRGB linear luma and extraction: everything x70_halo_extract reads. */
static void build_extract(const struct x70_halo_config *c, struct x70_halo_tables *t)
{
    u32 k, i, span;
    /* sRGB: v/12.92 up to 0.04045, else ((v + 0.055)/1.055)^2.4, v = k/510. */
    s32 base = log2_q24(53805);
    for (k = 0; k <= 510; ++k)
        t->linear[k] = k <= 20 ? (u16)((k * 6553500u + 329460u) / 658920u) :
            (u16)exp2_q16((log2_q24(100 * k + 2805) - base) * 12 / 5);
    t->linear[511] = 65535;
    span = 255 - c->threshold;
    for (i = 0; i < 256; ++i) {
        u32 e = i > c->threshold ? i - c->threshold : 0;
        u32 excess = (e * e * 255 + span * span / 2) / (span * span);
        u32 linear = (t->linear[2 * i] * 255u + 32767u) / 65535u;
#if FM_HALATION_EVEN
        /* Clipped white counts four times as much, so that a cell's mean tells a small lamp from a large dimmer
         * thing (even_source): 0..1023, 64 samples a row of a cell stay below 2^16. */
        excess += i <= CLIP_START ? 0 : i >= CLIP_END ? 768 : (i - CLIP_START) * 768 / (CLIP_END - CLIP_START);
#endif
        t->extract[i] = excess << 16 | linear;
    }
}

int x70_halo_prepare(const struct x70_halo_config *c, struct x70_halo_tables *t)
{
    u32 k, i, b, d;
    s32 base;
    if (!prepare_valid(c, t))
        return EINVAL_RESULT;
    t->ready = 0;
    build_extract(c, t);
    base = log2_q24(255);
    t->pool[0] = 0;
    for (i = 1; i < 256; ++i)
        t->pool[i] = (u16)exp2_q16((s32)(((s64)(log2_q24(i) - base) * (s32)c->pool) >> 8));
    d = c->surround_bright - c->surround_dark;
    for (i = 0; i < 256; ++i) {
        u32 n = i >= c->surround_bright ? 0 : i <= c->surround_dark ? d : c->surround_bright - i;
        t->weight[i] = (u16)((n * n * 65535u + d * d / 2) / (d * d));
    }
    for (k = 0; k <= X70_HALO_TINT_STEPS; ++k) {
        u32 rgb[3], code[3], lum, yg;
        struct fm_color_ycbcr8 ycbcr;
        if (c->tint == X70_HALO_TINT_NEUTRAL) { t->tint[k][0] = t->tint[k][1] = 0; continue; }
        for (i = 0; i < 3; ++i)
            rgb[i] = (X70_HALO_TINT_STEPS - k) *
                (c->tint == X70_HALO_TINT_RED ? red_core_color[i] : core_color[i]) + k *
                (c->tint == X70_HALO_TINT_RED ? red_outer_color[i] : red_color[i]);
        lum = (2126 * rgb[0] + 7152 * rgb[1] + 722 * rgb[2] + 5000) / 10000;
        for (i = 0; i < 3; ++i)
            code[i] = encode(t->linear, (16384 * rgb[i] + lum / 2) / lum);
        ycbcr = fm_color_rgb_to_ycbcr601(code[0], code[1], code[2]);
        yg = ycbcr.y;
        t->tint[k][0] = (short)(((s32)code[2] - (s32)yg) * 145 / (s32)yg);
        t->tint[k][1] = (short)(((s32)code[0] - (s32)yg) * 183 / (s32)yg);
    }
    /* Keep every glow code: pairing codes here creates two-code contours
     * in dark gradients after bilinear interpolation. */
    for (i = 0; i < 256; ++i) {
        u32 code = 0;
        for (b = 0; b < 256; ++b) {
            u32 v = (u32)t->linear[2 * i] + t->linear[2 * b];
            /* Same <= midpoint tie as encode(), including repeated midpoints. */
            while (code < 255 && t->linear[2 * code + 1] <= v)
                ++code;
            t->add[i][b] = (unsigned char)(code > i ? code - i : 0);
        }
    }
    t->config = *c;
    t->ready = 1;
    return 0;
}

/* ---- Geometry and validation. ---- */

static u32 shift_of(u32 r) { u32 s = 0; while ((1u << s) < r) ++s; return s; }

static int raster_valid(const struct x70_halo_raster *p)
{
    return p && !((address)p & 3) && p->data && !((address)p->data & 3) && p->width && p->height &&
        p->width <= 8192 && p->height <= 8192 && !(p->width & 1) && !(p->stride & 3) &&
        p->stride >= p->width * 2 && p->stride <= 65536 && (address)p->data <= ~(address)0 - p->height * p->stride;
}

#define ZOOM_FOOTPRINT 60u    /* Q8 spread units: the interpolation's cell, x70_halo_zoom_scale */

unsigned int x70_halo_zoom_scale(unsigned int zoom, unsigned int base, unsigned int cell, unsigned int spread)
{
    u32 scale, shrink;
    if (!cell)
        return 256;
    scale = (base * zoom / 16u + cell / 2u) / cell;      /* 256 x base x zoom / 4096 / cell */
    if (!spread)
        spread = 256;
    if (scale < 256) {
        shrink = ((256u - scale) * ZOOM_FOOTPRINT + spread / 2u) / spread;
        scale = shrink < scale ? scale - shrink : 0;
    }
    return scale < 64 ? 64 : scale > 512 ? 512 : scale;
}

int x70_halo_cells(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    u32 *columns, u32 *rows)
{
    u32 r;
    if (!raster_valid(p) || !t || ((address)t & 3) || t->ready != 1 || !columns || !rows)
        return EINVAL_RESULT;
    r = t->config.reduction;
    *columns = (p->width + r - 1) / r;
    *rows = (p->height + r - 1) / r;
    return 0;
}

int x70_halo_map_cells(const struct x70_halo_cell_planes *from, u32 width, u32 height,
    const struct x70_halo_cell_planes *to, u32 target_width, u32 target_height)
{
    u32 cols, rows, tcols, trows, tx, ty, fx, fy, x0, x1, y0, y1, fx0, fx1, fy0, fy1;
    u32 xq, xr, yq, yr, xsq, xsr, ysq, ysr;
    if (!from || !to || !from->excess || !from->linear || !to->excess || !to->linear ||
        (((address)from->excess | (address)from->linear | (address)to->excess | (address)to->linear) & 1))
        return EINVAL_RESULT;
    if (!width || !height || !target_width || !target_height || width > 8192 || height > 8192 ||
        target_width > 8192 || target_height > 8192 || (width & 1) || (target_width & 1) ||
        from->cell < 4 || from->cell > 64 || (from->cell & 3) ||
        to->cell < 4 || to->cell > 64 || (to->cell & 3))
        return EINVAL_RESULT;
    cols = (width + from->cell - 1) / from->cell;
    rows = (height + from->cell - 1) / from->cell;
    tcols = (target_width + to->cell - 1) / to->cell;
    trows = (target_height + to->cell - 1) / to->cell;
    if (from->columns != cols || from->rows != rows || to->columns != tcols || to->rows != trows ||
        overlap((address)from->excess, cols * rows * 2u, (address)from->linear, cols * rows * 2u) ||
        overlap((address)to->excess, tcols * trows * 2u, (address)to->linear, tcols * trows * 2u) ||
        overlap((address)from->excess, cols * rows * 2u, (address)to->excess, tcols * trows * 2u) ||
        overlap((address)from->excess, cols * rows * 2u, (address)to->linear, tcols * trows * 2u) ||
        overlap((address)from->linear, cols * rows * 2u, (address)to->excess, tcols * trows * 2u) ||
        overlap((address)from->linear, cols * rows * 2u, (address)to->linear, tcols * trows * 2u))
        return EINVAL_RESULT;
    /* A boundary i is ceil(i * cell * source / target) while i * cell < target, else source; stepped with
     * quotient and remainder so no division runs per cell. */
    xsq = (to->cell * width) / target_width;
    xsr = (to->cell * width) % target_width;
    ysq = (to->cell * height) / target_height;
    ysr = (to->cell * height) % target_height;
    yq = 0;
    yr = 0;
    y0 = 0;
    for (ty = 0; ty < trows; ++ty) {
        yq += ysq;
        yr += ysr;
        if (yr >= target_height) { yr -= target_height; ++yq; }
        y1 = (ty + 1u) * to->cell >= target_height ? height : yq + (yr != 0);
        if (y1 <= y0)
            return EINVAL_RESULT;
        fy0 = y0 / from->cell;
        fy1 = (y1 - 1u) / from->cell;
        xq = 0;
        xr = 0;
        x0 = 0;
        fx0 = 0;
        fx1 = 0;
        for (tx = 0; tx < tcols; ++tx) {
            u64 sum_e = 0, sum_b = 0;
            u32 total = 0, at;
            xq += xsq;
            xr += xsr;
            if (xr >= target_width) { xr -= target_width; ++xq; }
            x1 = (tx + 1u) * to->cell >= target_width ? width : xq + (xr != 0);
            if (x1 <= x0)
                return EINVAL_RESULT;
            while ((fx0 + 1u) * from->cell <= x0) ++fx0;
            if (fx1 < fx0) fx1 = fx0;
            while ((fx1 + 1u) * from->cell < x1) ++fx1;
            for (fy = fy0; fy <= fy1; ++fy) {
                u32 sy0 = fy * from->cell, sy1 = (fy + 1u) * from->cell;
                u32 oy;
                if (sy1 > height) sy1 = height;
                oy = (y1 < sy1 ? y1 : sy1) - (y0 > sy0 ? y0 : sy0);
                if (!oy) continue;
                for (fx = fx0; fx <= fx1; ++fx) {
                    u32 sx0 = fx * from->cell, sx1 = (fx + 1u) * from->cell;
                    u32 ox, w, src = fy * cols + fx;
                    if (sx1 > width) sx1 = width;
                    ox = (x1 < sx1 ? x1 : sx1) - (x0 > sx0 ? x0 : sx0);
                    if (!ox) continue;
                    w = ox * oy;
                    sum_e += (u64)w * from->excess[src];
                    sum_b += (u64)w * from->linear[src];
                    total += w;
                }
            }
            at = ty * tcols + tx;
            if (total <= 65536u) {
                u32 se = (u32)sum_e, sb = (u32)sum_b;
                to->excess[at] = (u16)((se + total / 2u) / total);
                to->linear[at] = (u16)((sb + total / 2u) / total);
            } else {
                to->excess[at] = (u16)((sum_e + total / 2u) / total);
                to->linear[at] = (u16)((sum_b + total / 2u) / total);
            }
            x0 = x1;
        }
        y0 = y1;
    }
    return 0;
}

static int workspace_valid(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 cells, u32 columns)
{
    u32 i, j, raster = p->height * p->stride;
    if (!w || ((address)w & 3) || !w->columns || ((address)w->columns & 3)) return EINVAL_RESULT;
    if (w->cells < cells || w->column_capacity < columns) return ENOMEM_RESULT;
    if ((address)w->columns > ~(address)0 - columns * 4 || overlap((address)w->columns, columns * 4, (address)p->data, raster) ||
        overlap((address)w->columns, columns * 4, (address)t, sizeof(*t))) return EINVAL_RESULT;
    for (i = 0; i < 4; ++i) {
        address a = (address)w->plane[i];
        if (!a || (a & 3) || a > ~(address)0 - cells * 2 || overlap(a, cells * 2, (address)p->data, raster) ||
            overlap(a, cells * 2, (address)t, sizeof(*t)) || overlap(a, cells * 2, (address)w, sizeof(*w)) ||
            overlap(a, cells * 2, (address)w->columns, columns * 4)) return EINVAL_RESULT;
        for (j = 0; j < i; ++j)
            if (overlap(a, cells * 2, (address)w->plane[j], cells * 2)) return EINVAL_RESULT;
    }
    return 0;
}

int x70_halo_measure_draft(const unsigned char *plane, u32 width, u32 height, u32 stride,
    struct x70_halo_tables *t, struct x70_halo_workspace *w, u32 *accumulators,
    u32 cell_full, u32 target_width, u32 target_height)
{
    struct x70_halo_raster source;
    struct x70_halo_cell_planes from, to;
    u32 cols, rows, cells, full_cols, full_rows, full_cells, cell, i;
    int status;
    if (!plane || !t || !w || !accumulators || t->ready != 1 ||
        !width || !height || !target_width || !target_height || (width & 1) || (target_width & 1) ||
        width > 8192 || height > 8192 || target_width > 8192 || target_height > 8192 ||
        (stride & 3) || stride < width * 2 ||
        cell_full < 4 || cell_full > 64 || (cell_full & 3) ||
        t->config.reduction < 4 || t->config.reduction > 64 || (t->config.reduction & 3))
        return EINVAL_RESULT;
    cell = t->config.reduction;
    cols = (target_width + cell - 1) / cell;
    rows = (target_height + cell - 1) / cell;
    cells = cols * rows;
    full_cols = (width + cell_full - 1) / cell_full;
    full_rows = (height + cell_full - 1) / cell_full;
    full_cells = full_cols * full_rows;
    if (!w->columns || w->cells < full_cells || w->cells < cells || w->column_capacity < full_cols ||
        w->column_capacity < cols)
        return ENOMEM_RESULT;
    source.data = (unsigned char *)plane;
    source.width = width;
    source.height = height;
    source.stride = stride;
    t->config.reduction = cell_full;
    status = x70_halo_extract(&source, t, w, 0, full_rows, accumulators);
    t->config.reduction = cell;
    if (status)
        return status;
    from.excess = w->plane[0];
    from.linear = w->plane[1];
    from.columns = full_cols;
    from.rows = full_rows;
    from.cell = cell_full;
    to.excess = w->plane[2];
    to.linear = w->plane[3];
    to.columns = cols;
    to.rows = rows;
    to.cell = cell;
    status = x70_halo_map_cells(&from, width, height, &to, target_width, target_height);
    if (status)
        return status;
    for (i = 0; i < cells; ++i) {
        w->plane[0][i] = w->plane[2][i];
        w->plane[1][i] = w->plane[3][i];
    }
    return 0;
}

/* ---- Extraction: every other row, one read of each word. ---- */

int x70_halo_extract(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 first, u32 count, u32 *accumulators)
{
    u32 mw, mh, r, full, full_cells, by, bx, y, x;
    int status = x70_halo_cells(p, t, &mw, &mh);
    if (status) return status;
    if ((status = workspace_valid(p, t, w, mw * mh, mw))) return status;
    if (first > mh || count > mh - first || !accumulators || ((address)accumulators & 3) ||
        (address)accumulators > ~(address)0 - mw * 8 ||
        overlap((address)accumulators, mw * 8, (address)p->data, p->height * p->stride)) return EINVAL_RESULT;
    for (x = 0; x < 4; ++x)
        if (overlap((address)accumulators, mw * 8, (address)w->plane[x], mw * mh * 2)) return EINVAL_RESULT;
    r = t->config.reduction;
    full = 2 * shift_of(r) - 1;                             /* log2(r * r / 2) */
    full_cells = p->width / r;
    for (by = first; by < first + count; ++by) {
        u32 *sum_e = accumulators, *sum_b = accumulators + mw;
        u32 y_end = by * r + r > p->height ? p->height : by * r + r, sample_rows;
        for (bx = 0; bx < mw; ++bx) sum_e[bx] = sum_b[bx] = 0;
        for (y = by * r; y < y_end; y += 2) {
            const u32 *row = (const u32 *)(p->data + y * p->stride);
            x70_halo_extract_row(row, sum_e, sum_b, full_cells, r >> 1, t->extract);
            for (bx = full_cells; bx < mw; ++bx) {
                u32 x_end = bx * r + r > p->width ? p->width : bx * r + r, sum = 0;
#if FM_HALATION_EVEN
                sum = cell_sum(row + (bx * r >> 1), (x_end - bx * r) >> 1, t->extract);
#else
                for (x = bx * r; x < x_end; x += 2) {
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
        sample_rows = (y_end - by * r + 1) >> 1;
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
    return 0;
}

/* ---- Mask stage (reduced resolution). ---- */

#if !FM_HALATION_EVEN
static u32 reciprocal(u32 n) { return (65536 + n / 2) / n; }

static u32 valid_count(u32 at, u32 radius, u32 n)
{
    u32 low = at > radius ? at - radius : 0, high = at + radius >= n ? n - 1 : at + radius;
    return high - low + 1;
}
#endif

/* The mask: the light of a whole-frame mask (pre-merge 20ced650be), bit for bit, from less work. The pooled source is 0 outside the box of cells with excess, so the surround is found only there (its
 * area means and minima only as far as they reach), and the light is 0 outside the weighted source's box
 * grown by the blurs' reach (a zero-padded box of zeros is zeros), so the blurs and the light run inside
 * it alone; a frame without excess stops after pooling. Surround minima are van Herk / Gil-Werman running
 * minima, box means take one loop per case of the window's ends, the horizontal means' reciprocals are
 * computed once per column, and the knee's raw^2 / (raw + floor) is 32-bit below raw 2^16. Every box
 * below runs over a w x h rectangle of cells whose rows are s entries apart. */

/* (sum * d + 0.5) / 32768, at most 65535. */
static inline u32 box_mean(u32 sum, u32 d)
{
    u32 v = (sum * d + 16384) >> 15;
    return v > 65535 ? 65535 : v;
}

/* Zero-padded box mean, radius `radius`: rows src -> temporary, columns temporary -> dst. dst may equal
 * src. */
static void box(const u16 *src, u16 *dst, u16 *temporary, u32 w, u32 h, u32 s, u32 radius, u32 *columns)
{
    u32 d = (32768 + (2 * radius + 1) / 2) / (2 * radius + 1), x, y;
    u32 grow = w > radius ? w - radius : 0, first = radius < grow ? radius : grow;
    for (y = 0; y < h; ++y) {
        const u16 *in = src + y * s;
        u16 *out = temporary + y * s;
        u32 sum = 0;
        for (x = 0; x < radius && x < w; ++x) sum += in[x];
        for (x = 0; x < first; ++x) {
            sum += in[x + radius];
            out[x] = (u16)box_mean(sum, d);
        }
        for (; x < grow; ++x) {
            sum += in[x + radius];
            out[x] = (u16)box_mean(sum, d);
            sum -= in[x - radius];
        }
        for (; x < radius && x < w; ++x)
            out[x] = (u16)box_mean(sum, d);
        for (; x < w; ++x) {
            out[x] = (u16)box_mean(sum, d);
            sum -= in[x - radius];
        }
    }
    for (x = 0; x < w; ++x) columns[x] = 0;
    for (y = 0; y < radius && y < h; ++y)
        for (x = 0; x < w; ++x) columns[x] += temporary[y * s + x];
    for (y = 0; y < h; ++y) {
        u16 *out = dst + y * s;
        const u16 *add = y + radius < h ? temporary + (y + radius) * s : 0;
        const u16 *remove = y >= radius ? temporary + (y - radius) * s : 0;
        if (add && remove)
            for (x = 0; x < w; ++x) {
                u32 c = columns[x] + add[x];
                out[x] = (u16)box_mean(c, d);
                columns[x] = c - remove[x];
            }
        else if (add)
            for (x = 0; x < w; ++x) {
                u32 c = columns[x] + add[x];
                out[x] = (u16)box_mean(c, d);
                columns[x] = c;
            }
        else if (remove)
            for (x = 0; x < w; ++x) {
                u32 c = columns[x];
                out[x] = (u16)box_mean(c, d);
                columns[x] = c - remove[x];
            }
        else
            for (x = 0; x < w; ++x)
                out[x] = (u16)box_mean(columns[x], d);
    }
}

/* Zero-padded box mean of fractional radius `q8` (r + f/256, f > 0): the 2r + 1 inner taps weigh 256 and
 * the two next ones f, divided by 256 (2r + 1) + 2f. Rows src -> temporary, columns temporary -> dst. */
static u32 fractional_mean(u32 inner, u32 ends, u32 f, u32 m)
{
    u32 v = (u32)(((u64)(inner * 256u + f * ends) * m + (1u << 30)) >> 31);
    return v > 65535 ? 65535 : v;
}

/* One cell of a fractional row, any position: the window's ends tested. */
static inline u32 fraction_cell(const u16 *in, u32 x, u32 w, u32 r, u32 *sum, u32 f, u32 m)
{
    u32 ends = (x > r ? in[x - r - 1] : 0) + (x + r + 1 < w ? in[x + r + 1] : 0), v;
    if (x + r < w) *sum += in[x + r];
    v = fractional_mean(*sum, ends, f, m);
    if (x >= r) *sum -= in[x - r];
    return v;
}

static void box_fraction(const u16 *src, u16 *dst, u16 *temporary, u32 w, u32 h, u32 s, u32 q8, u32 *columns)
{
    u32 r = q8 >> 8, f = q8 & 255, x, y;
    u32 m = (u32)(((1ull << 31) + (256u * (2 * r + 1) + 2 * f) / 2) / (256u * (2 * r + 1) + 2 * f));
    /* Cells [inside, outside) have both ends and both window ends in the row. */
    u32 inside = r + 1 < w ? r + 1 : w, outside = w > r + 1 ? w - r - 1 : 0;
    if (outside < inside) outside = inside;
    for (y = 0; y < h; ++y) {
        const u16 *in = src + y * s;
        u16 *out = temporary + y * s;
        u32 sum = 0;
        for (x = 0; x < r && x < w; ++x) sum += in[x];
        for (x = 0; x < inside; ++x)
            out[x] = (u16)fraction_cell(in, x, w, r, &sum, f, m);
        for (; x < outside; ++x) {
            sum += in[x + r];
            out[x] = (u16)fractional_mean(sum, in[x - r - 1] + in[x + r + 1], f, m);
            sum -= in[x - r];
        }
        for (; x < w; ++x)
            out[x] = (u16)fraction_cell(in, x, w, r, &sum, f, m);
    }
    for (x = 0; x < w; ++x) columns[x] = 0;
    for (y = 0; y < r && y < h; ++y)
        for (x = 0; x < w; ++x) columns[x] += temporary[y * s + x];
    for (y = 0; y < h; ++y) {
        u16 *out = dst + y * s;
        const u16 *add = y + r < h ? temporary + (y + r) * s : 0;
        const u16 *remove = y >= r ? temporary + (y - r) * s : 0;
        const u16 *before = y > r ? temporary + (y - r - 1) * s : 0;
        const u16 *after = y + r + 1 < h ? temporary + (y + r + 1) * s : 0;
        if (add && remove && before && after)
            for (x = 0; x < w; ++x) {
                u32 c = columns[x] + add[x];
                out[x] = (u16)fractional_mean(c, before[x] + after[x], f, m);
                columns[x] = c - remove[x];
            }
        else
            for (x = 0; x < w; ++x) {
                if (add) columns[x] += add[x];
                out[x] = (u16)fractional_mean(columns[x], (before ? before[x] : 0u) + (after ? after[x] : 0u), f, m);
                if (remove) columns[x] -= remove[x];
            }
    }
}

/* A box of radius q8 / 256 cells: the integer box when the radius is whole. */
static void box_q8(const u16 *src, u16 *dst, u16 *temporary, u32 w, u32 h, u32 s, u32 q8, u32 *columns)
{
    if (q8 & 255)
        box_fraction(src, dst, temporary, w, h, s, q8, columns);
    else
        box(src, dst, temporary, w, h, s, q8 >> 8, columns);
}

static void blur4(const u16 *src, u16 *dst, u16 *temporary, u32 w, u32 h, u32 s, u32 q8, u32 *columns)
{
    box_q8(src, dst, temporary, w, h, s, q8, columns);
    box_q8(dst, dst, temporary, w, h, s, q8, columns);
    box_q8(dst, dst, temporary, w, h, s, q8, columns);
    box_q8(dst, dst, temporary, w, h, s, q8, columns);
}

/* A spread's box radius in Q8 cells: the radius times the spread scale and the glow size, at least 1/256. */
static u32 spread_q8(u32 radius, u32 scale, u32 spread)
{
    u32 v = radius * scale;
    if (spread)
        v = (v * spread + 128) >> 8;
    return v ? v : 1;
}

#if !FM_HALATION_EVEN
/* A whole-cell radius scaled by the config's spread scale, rounded, at least 1. */
static u32 scaled_cells(u32 radius, u32 scale)
{
    u32 v = (radius * scale + 128) >> 8;
    return v ? v : 1;
}

/* m[i] = min a[lo..hi], lo = max(0, i - r), hi = min(n - 1, i + r), of n entries `step` apart, into
 * out[i * ostep] (out may be a: entry i is written after every read of entries <= i + r). Every entry is
 * at most 255, the plain loop's start. Van Herk / Gil-Werman: in blocks of 2r + 1 from 0, a window spans
 * at most two, so its minimum is a block suffix's (suffix, n entries of scratch) and a block prefix's. */
static void running_min(const u16 *a, u32 step, u32 n, u32 r, u16 *out, u32 ostep, u16 *suffix)
{
    u32 width = 2 * r + 1, start, i, hi, prefix = 0, last = 0;
    for (start = 0; start < n; start += width) {
        u32 end = start + width < n ? start + width : n, run;
        const u16 *p = a + (end - 1) * step;
        run = *p;
        suffix[end - 1] = (u16)run;
        for (i = end - 1; i > start; --i) {
            u32 v;
            p -= step;
            v = *p;
            if (v < run) run = v;
            suffix[i - 1] = (u16)run;
        }
    }
    /* Windows ending at hi = i + r: the left ones (lo 0) within block 0, the others from lo = hi - 2r,
     * a block start or inside the block before hi's. */
    for (start = 0; start < n; start += width) {
        u32 end = start + width < n ? start + width : n;
        const u16 *p = a + start * step;
        prefix = 0xffff;
        last = start;
        for (hi = start; hi < end; ++hi, p += step) {
            u32 v = *p;
            if (v < prefix) prefix = v;
            if (hi >= 2 * r)
                out[(hi - r) * ostep] = (u16)(suffix[hi - 2 * r] < prefix ? suffix[hi - 2 * r] : prefix);
            else if (hi >= r)
                out[(hi - r) * ostep] = (u16)prefix;
        }
    }
    /* Windows cut at n - 1: in the last block (from `last`, prefix its minimum) or from the one before. */
    for (i = n > r ? n - r : 0; i < n; ++i) {
        u32 lo = i > r ? i - r : 0, m = suffix[lo];
        if (lo < last && prefix < m) m = prefix;
        out[i * ostep] = (u16)m;
    }
}
#endif

/* Every entry of the plane outside [x0, x1) x [y0, y1) becomes 0. */
static void clear_outside(u16 *plane, u32 mw, u32 mh, u32 x0, u32 x1, u32 y0, u32 y1)
{
    u32 x, y;
    for (y = 0; y < mh; ++y) {
        u16 *row = plane + y * mw;
        if (y < y0 || y >= y1) {
            for (x = 0; x < mw; ++x) row[x] = 0;
            continue;
        }
        for (x = 0; x < x0; ++x) row[x] = 0;
        for (x = x1; x < mw; ++x) row[x] = 0;
    }
}

/* The box [*x0, *x1) x [*y0, *y1) grown by `reach` cells in the frame. */
static void grow(u32 *x0, u32 *x1, u32 *y0, u32 *y1, u32 reach, u32 mw, u32 mh)
{
    *x0 = *x0 > reach ? *x0 - reach : 0;
    *y0 = *y0 > reach ? *y0 - reach : 0;
    *x1 = *x1 + reach < mw ? *x1 + reach : mw;
    *y1 = *y1 + reach < mh ? *y1 + reach : mh;
}

/* The box [*bx0, *bx1) x [*by0, *by1) of the entries of [x0, x1) x [y0, y1) that are not 0; *bx1 0 when
 * every one is. */
static void nonzero_box(const u16 *plane, u32 mw, u32 x0, u32 x1, u32 y0, u32 y1, u32 *bx0, u32 *bx1, u32 *by0,
    u32 *by1)
{
    u32 x, y;
    *bx0 = mw; *bx1 = 0; *by0 = y1; *by1 = 0;
    for (y = y0; y < y1; ++y) {
        const u16 *row = plane + y * mw;
        for (x = x0; x < x1 && !row[x]; ++x) {}
        if (x == x1) continue;
        if (x < *bx0) *bx0 = x;
        for (x = x1; !row[x - 1]; --x) {}
        if (x > *bx1) *bx1 = x;
        if (*by0 == y1) *by0 = y;
        *by1 = y + 1;
    }
}

#if FM_HALATION_EVEN
#define BLOCK 4u                        /* cells a side of a block of the wide maps */
#define MID 64u                         /* linear luma 0.25: the scene's cells count as at most this */
#define NEAR 14u                        /* cells: how far a light's own surroundings reach (about 280 px at 6240) */
/* Every pair below is a gentle ramp, none before the first value and all from the second. */
#define LIMIT_CODE 244                  /* a color channel's code from which it counts as at its limit ... */
#define LIMIT_STEPS 8                   /* ... and in how many codes it wholly does */
#define PALE_FULL 40                    /* chroma up to which a light's color takes nothing from that, ... */
#define PALE_NONE 80                    /* ... and from which it is a colored thing (cloth, a flower) */
#define SHARE_NONE 16u                  /* Q8 share of the bright light near a cell that is at the limit: how far it is ... */
#define SHARE_FULL 112u                 /* ... a light */
#define LIT_NONE 186u                   /* the same for a cell with stronger lights further off: likely only lit by them */
#define LIT_FULL 210u
#define OTHERS_FEW 5u                   /* Q8 share of the wide surroundings that is light at the limit: from here that ... */
#define OTHERS_MANY 14u                 /* ... stricter share holds, ... */
#define WITHIN_FEW 39u                  /* ... but not where a large light itself fills so much of the near ones (Q8) */
#define WITHIN_MANY 45u
#define PATIENCE 55u                    /* how much brighter the scene around a clear light may be (Q8 of MID) */
#define CLEAR_NONE 77u                  /* the share that makes a clear light */
#define CLEAR_FULL 154u
#define SKY_NONE 90u                    /* Q8 share of the wide surroundings from which it is more likely a sky or a big ... */
#define SKY_FULL 140u                   /* ... window, which gets no such patience */
#ifndef SIZE_LAMP
#define SIZE_LAMP 8u                    /* Q8 share of the surroundings that is bright light: up to this a lamp; below 16 */
#endif

static u32 root(u32 v)
{
    u32 r = 0, b = v ? 1u << ((31 - (u32)__builtin_clz(v)) & 30) : 0;
    for (; b; b >>= 2)
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
    return r;
}

/* The pooled light of an excess, Q16. Below 16/255 the table is read 16 times finer, `fine` = (1/16)^pool in Q15. */
static inline u32 pooled(const struct x70_halo_tables *t, u32 excess, u32 fine)
{
    return excess >= 4096 ? t->pool[excess >> 8] : (t->pool[excess >> 4] * fine) >> 15;
}

/* A cell's bright light and the clipped white in it, Q8 of 255 like the linear luma, from its excess. A cell of one
 * code below CLIP_START has its excess, at most 255, and nothing clipped. One part filled by a lamp has four times
 * its share, which its luma bounds: the lamp's share is both its bright light and its clipped white. */
static inline u32 bright_light(u32 excess, u32 linear)
{
    excess <<= 8 - EXCESS_BITS;
    return excess < linear ? excess : linear;
}
static inline u32 clipped_light(u32 excess, u32 linear)
{
    excess <<= 8 - EXCESS_BITS;
    return excess <= linear ? 0 : ((excess - linear) * 21845u) >> 16;
}

/* v's place between two values, Q8: 0 up to `from`, 256 from `to`. */
static inline u32 ramp(u32 v, u32 from, u32 to)
{
    return v <= from ? 0 : v >= to ? 256 : (v - from) * 256u / (to - from);
}

/* How much of the bright light of cell (x, y) is at the limit of the red or the green channel, Q8, from four pairs of
 * one row (a cell's upper, its neighbor's lower). A warm shade, a yellowish tube or a cyan ring reaches a channel's limit
 * long before its luma is white. Blue is left out, since a pale sky reaches it, and strong colors count less or nothing. */
static u32 channel_share(const struct x70_halo_raster *p, const struct x70_halo_tables *t, u32 x, u32 y)
{
    u32 r = t->config.reduction, x0 = x * r, y0 = y * r, all = 0, limit = 0, k;
    u32 wide = x0 + r > p->width ? p->width - x0 : r, high = y0 + r > p->height ? p->height - y0 : r;
    const u32 *row = (const u32 *)(p->data + (y0 + (high * ((x + y) & 1 ? 3 : 1) >> 2)) * p->stride);
    for (k = 0; k < 4; ++k) {
        u32 pixel = row[(x0 + (wide * (2 * k + 1) >> 3)) >> 1], light = t->extract[pixel & 255] >> 16;
        s32 cb = (s32)(pixel >> 16 & 255) - 128, cr = (s32)(pixel >> 24) - 128, red, over, pale;
        if (!light) continue;
        light = light < 32 ? 8 * light : 255;           /* all of it soon above the threshold, as in even_source */
        all += light;
        red = (359 * cr) >> 8;
        over = -(88 * cb + 183 * cr) >> 8;
        over = (s32)(pixel & 255) + (red > over ? red : over) - LIMIT_CODE;
        if (cb < 0) cb = -cb;
        if (cr < 0) cr = -cr;
        pale = PALE_NONE - (cb > cr ? cb : cr);
        if (over <= 0 || pale <= 0) continue;
        if (over > LIMIT_STEPS) over = LIMIT_STEPS;
        if (pale > PALE_NONE - PALE_FULL) pale = PALE_NONE - PALE_FULL;
        limit += light * (u32)(over * pale);
    }
    return all ? limit / ((PALE_NONE - PALE_FULL) * LIMIT_STEPS / 32) * 8 / all : 0;
}

/* Two boxes over a map of blocks. */
static void box_twice(u16 *map, u16 *temporary, u32 bw, u32 bh, u32 q8, u32 *columns)
{
    box_q8(map, map, temporary, bw, bh, bw, q8, columns);
    box_q8(map, map, temporary, bw, bh, bw, q8, columns);
}

/* The most within one block each way. */
static void most_near(u16 *map, u16 *temporary, u32 bw, u32 bh)
{
    u32 x, y;
    for (y = 0; y < bh; ++y)
        for (x = 0; x < bw; ++x) {
            const u16 *at = map + y * bw + x;
            u32 most = *at;
            if (x && at[-1] > most) most = at[-1];
            if (x + 1 < bw && at[1] > most) most = at[1];
            temporary[y * bw + x] = (u16)most;
        }
    for (y = 0; y < bh; ++y)
        for (x = 0; x < bw; ++x) {
            const u16 *at = temporary + y * bw + x;
            u32 most = *at;
            if (y && at[-(s32)bw] > most) most = at[-(s32)bw];
            if (y + 1 < bh && at[bw] > most) most = at[bw];
            map[y * bw + x] = (u16)most;
        }
}

/* A map of blocks at cell (x, y)'s center, held at the first and last block: up and down are the two rows, b and a
 * the Q3 places between them and between two blocks. 64 times the map's values. */
static inline u32 between(const u16 *up, const u16 *down, u32 at, u32 next, u32 a, u32 b)
{
    return (up[at] * (8 - a) + up[next] * a) * (8 - b) + (down[at] * (8 - a) + down[next] * a) * b;
}

/* The even source (FM_HALATION_EVEN, the X-T4): plane 0 (excess -> source) from planes 0 and 1. The excess starts
 * gradually (config.threshold), so a light's dimmer rim glows with its core, and two maps tell a light from a bright
 * thing, both of them smooth over about config.ring cells, so equal lights near one another glow alike:
 *
 *   the scene    how bright it is around here: the mean linear luma, no cell more than MID, and one above MID for
 *                less (half from twice MID), since it is more likely a light than its surroundings. The source weighs
 *                1 up to config.surround_dark, 0 from config.surround_bright (Q8 of MID): a white wall, a sheet of
 *                paper, a street by day have a bright scene around them;
 *   the lights   how much of the bright light near here (about NEAR cells) is at its limit: clipped white, or a pale color
 *                with its red or green clipped. Lights clip, while clothes, clouds and paper only come near it or have a
 *                clipped edge on a large bright side. Where there is much light at its limit in the wide surroundings and
 *                a cell's own is only a part of what is bright near it, it is likely lit by that light (white plastic
 *                beside a tube) and must have a larger share; not within a large light itself, whose dimmer rim belongs
 *                to it. Each block goes in by the square root of its light, so a small lamp beside a large window still
 *                says what it is. A clear light may also have a brighter scene around it (PATIENCE): a tube before a grey
 *                wall glows, a sky between leaves does not;
 *   their size   how much of the surroundings is bright light. A cell of a lamp may give all its light, one of a large
 *                light less, by one over the square root of the size and never below LARGE_LIGHT, so a somewhat
 *                larger light glows only somewhat less. A limit and not a factor: a tube's dimmer rim keeps its light
 *                where its core loses some, so the sides come closer to one another.
 *
 * The maps are sums over blocks of BLOCK cells, blurred by two boxes; each is a ratio of two such sums, so the frame's
 * edges need no care. A cell takes all it needs from them, never its own share, so neighbors are treated alike.
 * Planes 2 and 3 and the columns are scratch. */
struct even {
    const u16 *linear;
    u16 *source, *temporary, *scene, *weight, *bright, *white, *near, *near_white, *limit, *lights;
    u32 mw, mh, bw, bh, blocks;
};

/* Where the maps are. */
static struct even even_places(const struct x70_halo_workspace *w, u32 mw, u32 mh)
{
    struct even e;
    e.mw = mw; e.mh = mh;
    e.bw = (mw + BLOCK - 1) / BLOCK; e.bh = (mh + BLOCK - 1) / BLOCK; e.blocks = e.bw * e.bh;
    e.linear = w->plane[1]; e.source = w->plane[0]; e.temporary = w->plane[2]; e.scene = w->plane[3];
    e.limit = e.weight = e.scene + e.blocks;
    e.lights = e.bright = e.weight + e.blocks;
    e.white = e.bright + e.blocks;
    e.near = e.white + e.blocks;
    e.near_white = e.near + e.blocks;
    return e;
}

static u32 even_ring(const struct x70_halo_config *c) { return c->ring * (c->scale ? c->scale : 256) / BLOCK; }

/* 0: nothing glows, the source is all 0. Else the maps are cleared, and gather, maps and weigh follow. */
static int even_begin(const struct x70_halo_tables *t, const struct even *e)
{
    u32 any = 0, i;
    for (i = 0; i < e->mw * e->mh; ++i) any |= e->source[i];
    if (!any) return 0;
    if (e->mw < 3 || e->mh < 3 || even_ring(&t->config) < 256) {        /* no surroundings to speak of */
        for (i = 0; i < e->mw * e->mh; ++i) e->source[i] = 0;
        return 0;
    }
    for (i = 0; i < 6 * e->blocks; ++i) e->scene[i] = 0;    /* six maps: at most 24 entries for 25 cells */
    return 1;
}

/* The sums of rows of blocks first .. end - 1, from their own cells alone: any order, or side by side. */
static void even_gather(const struct x70_halo_raster *p, const struct x70_halo_tables *t, const struct even *m,
    u32 first, u32 end)
{
    const u32 mw = m->mw, bw = m->bw, last = end * BLOCK < m->mh ? end * BLOCK : m->mh;
    const u16 *linear = m->linear;
    const u16 *source = m->source;
    u16 *scene = m->scene, *weight = m->weight, *bright = m->bright, *white = m->white, *near = m->near;
    u32 x, y;
    for (y = first * BLOCK; y < last; ++y) {
        u32 row = y / BLOCK * bw;
        const u16 *e = source + y * mw, *l = linear + y * mw;
        for (x = 0; x < mw; ++x) {
            u32 at = row + x / BLOCK, v = l[x] >> 8, n = 1024;
            if (v > MID) {
                n = v < 2 * MID ? 8 * (2 * MID + MID - v) : 512;
                v = MID;
            }
            scene[at] = (u16)(scene[at] + (v * n >> 6));    /* at most 16 x 1024 */
            weight[at] = (u16)(weight[at] + n);
            /* What is bright near here: anything from about code 160, wholly from 195, and light over the threshold. */
            v = l[x] >> 8;
            n = l[x] * ramp(v, 89, 140) >> 8;
            if (e[x]) {
                u32 light = bright_light(e[x], l[x]), share = clipped_light(e[x], l[x]) * 256u / (light | 1);
                bright[at] = (u16)(bright[at] + (light >> 4));  /* at most 16 x 4080 */
                if (share < 256) {
                    u32 channel = channel_share(p, t, x, y);
                    if (channel > share) share = channel;
                }
                if (share > 256) share = 256;
                light = (u32)e[x] << (11 - EXCESS_BITS);        /* eight times its excess, up to its luma */
                if (light > l[x]) light = l[x];
                white[at] = (u16)(white[at] + (light * share >> 12));
                if (light > n) n = light;
            }
            near[at] = (u16)(near[at] + (n >> 4));
        }
    }
}

/* The maps from the sums; the columns are scratch. */
static void even_maps(const struct x70_halo_tables *t, const struct even *m, u32 *columns)
{
    const struct x70_halo_config *c = &t->config;
    const u32 bw = m->bw, bh = m->bh, blocks = m->blocks;
    u16 *temporary = m->temporary, *scene = m->scene, *weight = m->weight, *bright = m->bright, *white = m->white;
    u16 *near = m->near, *near_white = m->near_white, *limit = m->limit, *lights = m->lights;
    u32 q8 = even_ring(c), near_q8 = NEAR * (c->scale ? c->scale : 256) / BLOCK, d = c->surround_bright - c->surround_dark, i;
    if (near_q8 < 256) near_q8 = 256;
    for (i = 0; i < blocks; ++i) {
        u32 all = near[i];
        bright[i] = (u16)root((u32)bright[i] << 16);
        if (!all) continue;                                     /* then nothing is white either */
        near_white[i] = white[i];
        white[i] = (u16)((u32)root(all << 16) * white[i] / all);        /* white is at most near */
    }
    box_twice(scene, temporary, bw, bh, q8, columns);
    box_twice(weight, temporary, bw, bh, q8, columns);
    box_twice(bright, temporary, bw, bh, q8, columns);
    box_twice(white, temporary, bw, bh, q8, columns);
    box_twice(near, temporary, bw, bh, near_q8, columns);
    box_twice(near_white, temporary, bw, bh, near_q8, columns);
    for (i = 0; i < blocks; ++i) {
        near[i] = (u16)(near[i] ? near_white[i] * 256u / near[i] : 0);
        near_white[i] >>= 8;
    }
    most_near(near_white, temporary, bw, bh);
    most_near(near_white, temporary, bw, bh);
    for (i = 0; i < blocks; ++i) {
        u32 v = weight[i] ? scene[i] * 256u / weight[i] : 256;
        u32 whole = weight[i], size = whole ? bright[i] * 1024u / whole : 0;   /* Q12; a block is at most 65535 and 16384 */
        u32 others = whole ? white[i] * 64u / whole : 0;    /* Q8 */
        u32 share = near[i], strict, n;
        n = PATIENCE * ramp(share, CLEAR_NONE, CLEAR_FULL) * (256 - ramp(others, SKY_NONE, SKY_FULL)) >> 16;
        v = v > n ? v - n : 0;
        n = v >= c->surround_bright ? 0 : v <= c->surround_dark ? d : c->surround_bright - v;
        scene[i] = (u16)(n * n * 4096u / (d * d));
        size = size <= 16 * SIZE_LAMP ? 4096 : root((16 * SIZE_LAMP << 24) / size);
        limit[i] = (u16)(size < 16 * LARGE_LIGHT ? 16 * LARGE_LIGHT : size);
        strict = ramp(others, OTHERS_FEW, OTHERS_MANY) * (256 - ramp(near_white[i], WITHIN_FEW, WITHIN_MANY)) >> 8;
        lights[i] = (u16)ramp(share, SHARE_NONE + ((LIT_NONE - SHARE_NONE) * strict >> 8),
            SHARE_FULL + ((LIT_FULL - SHARE_FULL) * strict >> 8));
    }
}

/* Rows of cells first .. end - 1: excess -> source, each cell by itself. */
static void even_weigh(const struct x70_halo_tables *t, const struct even *m, u32 first, u32 end)
{
    const u32 mw = m->mw, bw = m->bw, blocks = m->blocks;
    const u16 *linear = m->linear, *scene = m->scene, *limit = m->limit, *lights = m->lights;
    u16 *source = m->source;
    u32 fine = ((u32)t->pool[1] << 15) / t->pool[16], x, y;
    for (y = first; y < end; ++y) {
        /* A cell's center in blocks, Q3: (2 cell + 1 - BLOCK) / (2 BLOCK). */
        u32 fy = 2 * y + 1 > BLOCK ? 2 * y + 1 - BLOCK : 0, b = fy % (2 * BLOCK), up = fy / (2 * BLOCK) * bw;
        u32 down = up + bw < blocks ? up + bw : up;
        u16 *e = source + y * mw;
        for (x = 0; x < mw; ++x) {
            u32 fx, at, a, next, all, most, l = linear[y * mw + x];
            if (!e[x]) continue;
            fx = 2 * x + 1 > BLOCK ? 2 * x + 1 - BLOCK : 0; at = fx / (2 * BLOCK); a = fx % (2 * BLOCK);
            next = at + 1 < bw ? at + 1 : at;
            all = bright_light(e[x], l);
            if (!all) { e[x] = 0; continue; }
            all = (pooled(t, all, fine) * (between(lights + up, lights + down, at, next, a, b) >> 6)) >> 8;
            most = between(limit + up, limit + down, at, next, a, b) >> 2;              /* Q16 */
            if (all > most) all = most;
            e[x] = (u16)((all * (between(scene + up, scene + down, at, next, a, b) >> 3) + 16384) >> 15);
        }
    }
}

static void even_source(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 mw, u32 mh)
{
    const struct even m = even_places(w, mw, mh);
    if (!even_begin(t, &m)) return;
    even_gather(p, t, &m, 0, m.bh);
    even_maps(t, &m, w->columns);
    even_weigh(t, &m, 0, mh);
}
#endif

/* `weighed` (FM_HALATION_EVEN): plane 0 is the source already, the caller has run even_source or its parts. */
#if FM_HALATION_EVEN
static inline __attribute__((always_inline)) int mask_source(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, struct x70_halo_spreads *out, int weighed)
#else
int x70_halo_mask_source(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, struct x70_halo_spreads *out)
#endif
{
    const struct x70_halo_config *c;
    u32 mw, mh, scale, reach, spread;
    u32 ex0, ex1, ey0, ey1, sx0, sx1, sy0, sy1;
#if !FM_HALATION_EVEN
    u32 x, y, R, D, interior, ax0, ax1, ay0, ay1, hy0, hy1;
    u16 *bright, *light;
#endif
    u16 *source, *horizontal;
    u32 *columns;
    int status = x70_halo_cells(p, t, &mw, &mh);
    if (status) return status;
    if ((status = workspace_valid(p, t, w, mw * mh, mw))) return status;
    c = &t->config;
    scale = c->scale ? c->scale : 256;
#if FM_HALATION_EVEN
    source = w->plane[0]; horizontal = w->plane[2];
#else
    R = scaled_cells(c->ring, scale);
    source = w->plane[0]; bright = w->plane[1]; horizontal = w->plane[2]; light = w->plane[3];
#endif
    columns = w->columns;
#if FM_HALATION_EVEN
    if (!weighed) even_source(p, t, w, mw, mh);
    ex0 = ey0 = 0; ex1 = mw; ey1 = mh;
#else
    D = scaled_cells(c->dark_radius, scale);
    /* Pooled source; E = [ex0, ex1) x [ey0, ey1), the box of the cells it is not 0 in. */
    for (x = 0; x < mw * mh; ++x) source[x] = t->pool[source[x] >> 8];
    nonzero_box(source, mw, 0, mw, 0, mh, &ex0, &ex1, &ey0, &ey1);
    if (!ex1) {
        clear_outside(horizontal, mw, mh, 0, 0, 0, 0);
        return 0;
    }
    /* The surround of E's cells: the darkest area within R cells (row minima on rows A = [ay0, ay1) over
     * columns [ax0, ax1), then column minima), each area the in-frame mean over (2D+1)^2 cells of linear
     * luma (horizontal means over D cells on rows [hy0, hy1), Q8 extra bits, then vertical means into plane
     * 3), so small dark details on a bright surface do not count as a dark surround. A source glows by how
     * dark the dark side of its boundary is: point lights and the edges of windows or a flashlight's hot
     * spot against darker surroundings, not the interior of a large clipped area or a bright surface among
     * bright ones. The windows of E's cells lie inside these ranges, so each value is the whole frame's. */
    ax0 = ex0; ax1 = ex1; ay0 = ey0; ay1 = ey1;
    grow(&ax0, &ax1, &ay0, &ay1, R, mw, mh);
    hy0 = ay0 > D ? ay0 - D : 0;
    hy1 = ay1 + D < mh ? ay1 + D : mh;
    interior = reciprocal(2 * D + 1);
    for (x = ax0; x < ax1; ++x)
        columns[x] = x >= D && x + D < mw ? interior : reciprocal(valid_count(x, D, mw));
    for (y = hy0; y < hy1; ++y) {
        const u16 *b = bright + y * mw;
        u16 *h = horizontal + y * mw;
        u32 sum = 0, k = ax0 > D ? ax0 - D : 0;
        for (; k < ax0 + D && k < mw; ++k) sum += b[k] >> 8;
        for (x = ax0; x < ax1; ++x) {
            if (x + D < mw) sum += b[x + D] >> 8;
            h[x] = (u16)((sum * columns[x]) >> 8);
            if (x >= D) sum -= b[x - D] >> 8;
        }
    }
    for (x = ax0; x < ax1; ++x) columns[x] = 0;
    for (y = hy0; y < ay0 + D && y < mh; ++y)
        for (x = ax0; x < ax1; ++x) columns[x] += horizontal[y * mw + x];
    for (y = ay0; y < ay1; ++y) {
        u32 ry = y >= D && y + D < mh ? interior : reciprocal(valid_count(y, D, mh));
        u16 *a = light + y * mw;
        const u16 *add = y + D < mh ? horizontal + (y + D) * mw : 0;
        const u16 *remove = y >= D ? horizontal + (y - D) * mw : 0;
        for (x = ax0; x < ax1; ++x) {
            u32 mean;
            if (add) columns[x] += add[x];
            mean = (u32)(((u64)columns[x] * ry) >> 24);
            a[x] = (u16)(mean > 255 ? 255 : mean);
            if (remove) columns[x] -= remove[x];
        }
    }
    /* Plane 1 is free scratch until the red spread. */
    for (y = ay0; y < ay1; ++y)
        running_min(light + y * mw + ax0, 1, ax1 - ax0, R, horizontal + y * mw + ax0, 1, bright);
    for (x = ex0; x < ex1; ++x)
        running_min(horizontal + ay0 * mw + x, mw, ay1 - ay0, R, horizontal + ay0 * mw + x, mw, bright);
    for (y = ey0; y < ey1; ++y) {
        u16 *e = source + y * mw;
        const u16 *m = horizontal + y * mw;
        for (x = ex0; x < ex1; ++x)
            e[x] = (u16)((e[x] * (u32)t->weight[m[x]] + 32768) >> 16);
    }
#endif
    /* S: the weighted source's box (0 outside it) grown by the denoising box's and four spreads' reach. */
    nonzero_box(source, mw, ex0, ex1, ey0, ey1, &sx0, &sx1, &sy0, &sy1);
    if (!sx1) {
        clear_outside(horizontal, mw, mh, 0, 0, 0, 0);
        return 0;
    }
    spread = spread_q8(c->red_radius, scale, c->spread);
    if (spread_q8(c->halo_radius, scale, c->spread) > spread) spread = spread_q8(c->halo_radius, scale, c->spread);
    if (spread_q8(c->core_radius, scale, c->spread) > spread) spread = spread_q8(c->core_radius, scale, c->spread);
    reach = ((scale + 255) >> 8) + 4 * ((spread + 255) >> 8);
    grow(&sx0, &sx1, &sy0, &sy1, reach, mw, mh);
    /* Denoise the reduced source before spreading. Dark-surround weights already use area means; no
     * full-resolution noise enters those weights. */
    out->x0 = sx0; out->x1 = sx1; out->y0 = sy0; out->y1 = sy1; out->stride = mw; out->rows = mh;
    out->q8[X70_HALO_SPREAD_CORE] = spread_q8(c->core_radius, scale, c->spread);
    out->q8[X70_HALO_SPREAD_HALO] = spread_q8(c->halo_radius, scale, c->spread);
    out->q8[X70_HALO_SPREAD_RED] = spread_q8(c->red_radius, scale, c->spread);
    box_q8(source + sy0 * mw + sx0, source + sy0 * mw + sx0, horizontal + sy0 * mw + sx0, sx1 - sx0, sy1 - sy0, mw,
        scale, columns);
    return 1;
}

#if FM_HALATION_EVEN
int x70_halo_mask_source(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, struct x70_halo_spreads *out)
{
    return mask_source(p, t, w, out, 0);
}
#endif

void x70_halo_spread(const struct x70_halo_spreads *s, unsigned int which, const unsigned short *src,
    unsigned short *dst, unsigned short *temporary, unsigned int *columns)
{
    u32 at = s->y0 * s->stride + s->x0;
    blur4(src + at, dst + at, temporary + at, s->x1 - s->x0, s->y1 - s->y0, s->stride, s->q8[which], columns);
}

#if FM_HALATION_EVEN
/* The broad lobes' light: 11.3 times its square root, so a tube is brighter than a lamp by the square root of its
 * area, dense lights cannot build a veil, and every glow thins out evenly to nothing. (The knee below levels off at
 * 512, which a tube's glow reaches everywhere: one flat band with an end.) hp is at most 255 << 8. */
static inline u32 broad_light(u32 hp) { return root(hp << 11) >> 2; }
#else
/* Bound the broad lobes before gain: dense strings of sources cannot accumulate an arbitrarily bright veil. */
#define broad_light(hp) (((hp) * 512u) / ((hp) + 512u))     /* a macro: the other cameras keep their code to the instruction */
#endif

int x70_halo_mask_light(const struct x70_halo_tables *t, const struct x70_halo_workspace *w,
    const struct x70_halo_spreads *s, const unsigned short *core, const unsigned short *halo,
    const unsigned short *red)
{
    const struct x70_halo_config *c = &t->config;
    u16 *out = w->plane[2];
    u32 x, y, lit = 0;
    for (y = s->y0; y < s->y1; ++y)
        for (x = y * s->stride + s->x0; x < y * s->stride + s->x1; ++x) {
            u32 cp = (core[x] * c->core_weight) >> 8;
            u32 hp = (halo[x] * c->halo_weight + red[x] * c->red_weight) >> 8;
            u32 total, code, tint, raw, ly;
            if (!(cp | hp)) { out[x] = 0; continue; }
            hp = broad_light(hp);                   /* the narrow core stays as it is */
            total = cp + hp;
            raw = (total * c->gain) >> 8;
            /* raw * raw fits 32 bits below 2^16 (gain and weights make raw at most about 2^20). */
            ly = !raw ? 0 : raw < 65536 ? raw * raw / (raw + c->floor) : (u32)((u64)raw * raw / (raw + c->floor));
            if (!ly) { out[x] = 0; continue; }
            if (ly > 65535) ly = 65535;
            code = encode(t->linear, ly);
            if (!code || code < c->min_code) { out[x] = 0; continue; }
            tint = (hp * X70_HALO_TINT_STEPS + total / 2) / total;
            out[x] = (u16)(code | tint << 8);
            ++lit;
        }
    clear_outside(out, s->stride, s->rows, s->x0, s->x1, s->y0, s->y1);
    return (int)lit;
}

int x70_halo_mask(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w)
{
    struct x70_halo_spreads s;
    u16 *source = w->plane[0], *bright = w->plane[1], *horizontal = w->plane[2], *light = w->plane[3];
    int status = x70_halo_mask_source(p, t, w, &s);
    if (status <= 0) return status;
    /* Red -> plane 1, halo -> plane 3, core -> plane 0 (temporary 2). */
    x70_halo_spread(&s, X70_HALO_SPREAD_RED, source, bright, horizontal, w->columns);
    x70_halo_spread(&s, X70_HALO_SPREAD_HALO, source, light, horizontal, w->columns);
    x70_halo_spread(&s, X70_HALO_SPREAD_CORE, source, source, horizontal, w->columns);
    return x70_halo_mask_light(t, w, &s, source, light, bright);
}

/* ---- Compositing: lit tiles only. ---- */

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

/* Cubic B-spline interpolation of the cell light: smooth to the second
 * derivative (no plateau at a cell center, no crease at a cell edge, so the
 * glow keeps no trace of the cell grid) and never negative (it does not ring).
 *
 * Between four samples V0..V3 the curve is the cubic
 * f(u) = (A u^3 + B u^2 + C u + D) / 6, A = -V0 + 3V1 - 3V2 + V3,
 * B = 3V0 - 6V1 + 3V2, C = 3V2 - 3V0, D = V0 + 4V1 + V2, walked by forward
 * differences from u0 = 1/(2r) one pixel at a time: three adds a pixel. The
 * walk's start (f and three differences) is linear in V, so per tile each
 * cell row's start is computed once and walked down the tile the same way;
 * each pixel row takes its start from there. Down the tile the k-th
 * difference is carried << (0, L - 1, 2L - 2, 3L - 4) bits (2^L <= r): its
 * rounding stays far below a code at the end of a row (0.06 at r = 32) and
 * every value within half the s32 range. The light's color, a
 * slowly varying ratio, is the spline's at the tile's corners, interpolated
 * linearly in between. */
static void spline_weights(s32 *w, u32 r)        /* Q8 weights of the four cells at u0 */
{
    u32 u = 32768u / r, v = 65536 - u;
    u32 u2 = (u * u) >> 16, u3 = (u2 * u) >> 16, v2 = (v * v) >> 16, v3 = (v2 * v) >> 16;
    w[0] = (s32)((v3 * 256 + 196608) / 393216);  /* (1-u)^3/6 */
    w[3] = (s32)((u3 * 256 + 196608) / 393216);  /* u^3/6 */
    w[1] = (s32)(((3 * u3 + 4 * 65536 - 6 * u2) * 256 + 196608) / 393216);
    w[2] = 256 - w[0] - w[1] - w[3];
}

/* k[i] = n_i / (48 r^3) 2^scale, rounded: f(u0) from D, C, B, A; the first
 * difference from C, B, A; the second from B, A; the third from A. */
NOINLINE static void constants(s32 *k, u32 r, u32 scale)
{
    static const unsigned char power[10] = {3, 2, 1, 0, 2, 1, 0, 1, 0, 0};   /* n = factor r^power */
    static const unsigned char factor[10] = {8, 4, 2, 1, 8, 16, 26, 16, 72, 48};
    u32 i, j, d = 48 * r * r * r;
    for (i = 0; i < 10; ++i) {
        u64 n = factor[i];
        for (j = 0; j < power[i]; ++j) n *= r;
        k[i] = (s32)(((n << scale) + d / 2) / d);
    }
}

/* The walk's start d[0..3] from four samples: along a row from codes << 8
 * (products >> 16: << 23), down a tile from those (products >> 23: unscaled). */
NOINLINE static void walk_across(s32 *d, const s32 *k, s32 v0, s32 v1, s32 v2, s32 v3)
{
    s32 a = v3 - v0 + 3 * (v1 - v2), b = 3 * (v0 - 2 * v1 + v2), c = 3 * (v2 - v0), e = v0 + 4 * v1 + v2;
    d[0] = (s32)(((s64)e * k[0] + (s64)c * k[1] + (s64)b * k[2] + (s64)a * k[3] + 32768) >> 16);
    d[1] = (s32)(((s64)c * k[4] + (s64)b * k[5] + (s64)a * k[6] + 32768) >> 16);
    d[2] = (s32)(((s64)b * k[7] + (s64)a * k[8] + 32768) >> 16);
    d[3] = (s32)(((s64)a * k[9] + 32768) >> 16);
}


#define STEP(d) ((d)[0] += (d)[1], (d)[1] += (d)[2], (d)[2] += (d)[3])

/* A tile's walks (pairs.S reads these offsets): v[k] walks the row's k-th
 * difference down the tile, carried << carry[k - 1]; the color b, c (Q16
 * tint) and its per-pair steps sb, sr, each stepped per row by d*; the dither
 * hash's x term of the first pixel written and y term of the first row; the
 * pairs of the row before the first written (the frame's left edge). */
struct tile_walk {
    s32 v[4][4];
    u32 carry[3];
    s32 b, sb, c, sr, db, dsb, dc, dsr;
    u32 xh, yh, skip;
};

#if defined(__arm__)
void x70_halo_tile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add, struct tile_walk *w);
#else
/* The model of pairs.S: per row, the luma walk along it (Q8 codes << 15) a
 * pixel at a time and the color a pair at a time. */
static void x70_halo_tile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add, struct tile_walk *w)
{
    for (; rows; --rows, row = (u32 *)((unsigned char *)row + stride)) {
        s32 h0 = w->v[0][0], h1 = w->v[1][0] >> w->carry[0], h2 = w->v[2][0] >> w->carry[1];
        s32 h3 = w->v[3][0] >> w->carry[2], b = w->b, c = w->c, k;
        u32 xh = w->xh, yh = w->yh, *p = row, *end = row + pairs, i;
        for (k = 0; k < 4; ++k) { w->v[k][0] += w->v[k][1]; w->v[k][1] += w->v[k][2]; w->v[k][2] += w->v[k][3]; }
        w->b += w->db; w->c += w->dc;
        for (i = w->skip; i; --i) { h0 += h1; h1 += h2; h2 += h3; h0 += h1; h1 += h2; h2 += h3; b += w->sb; c += w->sr; }
        for (; p < end; ++p) {
            u32 pixel = *p, v0 = pixel & 255, v1 = (pixel >> 8) & 255;
            /* Coordinate hash: no mutable random state, so range/core
             * splits produce identical pixels. Sub-code dither only. */
            u32 n0 = xh ^ yh, n1 = (xh + 0x1f123bb5u) ^ yh, c0, c1, d0, d1, sum;
            n0 ^= n0 >> 16; n1 ^= n1 >> 16;
            c0 = clip8(((h0 >> 7) + (s32)(n0 & 65535)) >> 16);
            h0 += h1; h1 += h2; h2 += h3;
            c1 = clip8(((h0 >> 7) + (s32)(n1 & 65535)) >> 16);
            h0 += h1; h1 += h2; h2 += h3;
            d0 = add[v0 << 8 | c0]; d1 = add[v1 << 8 | c1]; sum = d0 + d1;
            if (sum) {
                s32 kbp = (b + 32768) >> 16, krp = (c + 32768) >> 16;
                *p = (v0 + d0) | (v1 + d1) << 8 |
                    clip8((s32)((pixel >> 16) & 255) + (((s32)sum * kbp + 256) >> 9)) << 16 |
                    clip8((s32)(pixel >> 24) + (((s32)sum * krp + 256) >> 9)) << 24;
            }
            b += w->sb; c += w->sr;
            xh += 2 * 0x1f123bb5u;
        }
        w->sb += w->dsb; w->sr += w->dsr;
        w->yh += 0x5f356495u;
    }
}
#endif

/* Compositing by tile rows or by pixel rows (x70_halo_composite_rows, a split into row bands for two
 * cores): the same tiles and bytes either way. The B-spline walk's per-tile set-up is compiled for speed.
 * Where FM_HALATION_HALF is 1 (the X30), config.half 1 is FAST, the X30's pre-merge smoothstep look (below). */

/* A cell size's walk constants: set up on a call's first lit tile (they take 20 64-bit divisions). */
struct composite_setup {
    s32 w0[4], across[10], down[10];
    u32 carry[4], step;
    u32 ready;
    const short *cb, *cr;               /* X70_HALO_TINT_CELLS: the cells' colors */
#ifdef FM_HALO_TILE_CHOICE
    void (*tile)(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add, struct tile_walk *w);
    const unsigned char *add;
#endif
};

/* A call's set-up: its picture's workspace, and the pixel loop a tile runs: x70_halo_tile on the tables' add. A build
 * with a second loop of the same bytes defines FM_HALO_TILE_CHOICE (halation_lanes.c), and the set-up then names the
 * loop and what it gets as `add`. */
static inline __attribute__((always_inline)) void composite_begin(struct composite_setup *s, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w)
{
    s->ready = 0;
    s->cb = (const short *)w->plane[1];
    s->cr = (const short *)w->plane[3];
#ifdef FM_HALO_TILE_CHOICE
    s->tile = x70_halo_tile;
    s->add = &t->add[0][0];
#else
    (void)t;
#endif
}
#ifdef FM_HALO_TILE_CHOICE
#define TILE_LOOP(s, t, row, stride, rows, pairs, w) (s)->tile(row, stride, rows, pairs, (s)->add, w)
#else
#define TILE_LOOP(s, t, row, stride, rows, pairs, w) x70_halo_tile(row, stride, rows, pairs, &(t)->add[0][0], w)
#endif

NOINLINE SMALL static void composite_setup(struct composite_setup *s, u32 r)
{
    u32 L;
    for (L = 0; (2u << L) <= r; ++L) {}
    s->carry[0] = 0; s->carry[1] = L - 1; s->carry[2] = 2 * L - 2; s->carry[3] = 3 * L - 4;
    spline_weights(s->w0, r);
    constants(s->across, r, 31);      /* code << 8 -> << 23 */
    constants(s->down, r, 23);        /* unscaled */
    s->step = 65536 / r;              /* Q16 1/r: the color's step per row; per pair 2/r */
    s->ready = 1;
}

/* v << carry for a signed v: the shift itself is unsigned, since C leaves a negative one undefined. */
static inline s64 carried(s32 v, u32 carry) { return (s64)((u64)(s64)v << carry); }

/* walk_down's sums written out (the same 64-bit terms and rounding). */
static inline void walk_down_fast(s32 *d, const s32 *k, s64 v0, s64 v1, s64 v2, s64 v3)
{
    s64 e = v0 + 4 * v1 + v2, c = 3 * (v2 - v0), b = 3 * (v0 - 2 * v1 + v2), a = v3 - v0 + 3 * (v1 - v2);
    d[0] = (s32)(((1 << 22) + e * k[0] + c * k[1] + b * k[2] + a * k[3]) >> 23);
    d[1] = (s32)(((1 << 22) + c * k[4] + b * k[5] + a * k[6]) >> 23);
    d[2] = (s32)(((1 << 22) + b * k[7] + a * k[8]) >> 23);
    d[3] = (s32)(((1 << 22) + a * k[9]) >> 23);
}

#if FM_HALATION_HALF
/* FAST (config.half 1; the X30's look before the B-spline, 38f13f1424, byte for byte): per tile the 2 x 2
 * cells around it, smoothstep between their centers (smooth_weights, Q8 per pixel of r), bilinear in the
 * column x0 (a) and x1 (b) value of each row: h, Cb and Cr each a + b wy per row and a + b wy + (a' + b' wy) wx
 * per pixel. One light value per 2 x 2 block, its top left pixel's (weights and dither), each pixel adding
 * it on its own Y; the chroma is each row's at the pair's first pixel. */
struct half_tile {
    s32 a1, b1, a2, b2, a3, b3, a4, b4, a5, b5, a6, b6;
    u32 nx;                                            /* the first pixel's x * NOISE_X */
};
/* A lit tile as FAST keeps it: its first pixel's byte offset from the band's first pixel (x0), its pairs,
 * its first pixel's weight index, its terms. */
struct half_kept {
    u32 xoff, pairs, wx;
    struct half_tile tile;
};
/* One band of a tile row (pairs.S's x70_halo_band_half reads these offsets): rows `rows` from `first`
 * (pixel x0 of the band's first row ys, `stride` apart), wy the weight of row ys, ny = ys NOISE_Y; odd:
 * ys is a block's second row (a band split), whose top row (wy[-1]) is filled first without being
 * written. Its tiles are tiles + columns[i] X70_HALO_WALK_BYTES, i < count. */
struct half_band {
    unsigned char *first;
    const u32 *weights, *wy;
    const unsigned char *add, *tiles;
    const u16 *columns;
    u32 count, rows, stride, ny, odd;
};
#endif

/* x70_halo_composite_rows' walks of one tile row (X70_HALO_WALKS_BYTES): a X70_HALO_WALK_HEADER-byte header
 * with which tile row's lit tiles they hold (tile_row, 1 + the tile row; FAST's with bit 31 set) and the
 * lit tile columns; then per tile column its tile's kept walks (X70_HALO_WALK_BYTES): its last band's walk
 * at that band's first row and as its rows left it, with the band's rows and the tile's first pixel column
 * and pairs. A band going on downward from that band's last row runs the second as it is, one going on
 * upward from its first row the first as it is, and one further on in either direction a copy of it
 * stepped down: a tile is set up once per caller and tile row, in whatever order the bands come. FAST
 * keeps each lit tile's terms (fast), for any band of the tile row. */
/* The header and each kept walk hold their words whatever the pointer width (no pointers in them). */
union walks_header {
    struct { u32 tile_row, x0, x1, lit; u16 columns[312]; };
    u32 words[X70_HALO_WALK_HEADER / 4];
};
struct kept_walk {
    union {
        struct {
            u32 bottom, xs, pairs, pad;               /* the last band's last row (the next one downward starts
                                                        * there); the tile's first pixel column and pairs */
            struct tile_walk last, head;              /* the last band's walk as its rows left it; the tile
                                                        * row's walk at its first raster row */
        };
#if FM_HALATION_HALF
        struct half_kept fast;
#endif
        u32 words[X70_HALO_WALK_BYTES / 4];
    };
};
struct walks {
    union walks_header h;
    struct kept_walk walk[];
};
_Static_assert(sizeof(struct walks) == X70_HALO_WALK_HEADER && sizeof(struct kept_walk) == X70_HALO_WALK_BYTES,
    "X70_HALO_WALKS_BYTES");

/* A walk (a copy) stepped down `rows` rows, as the tile's rows step it. */
static inline void step_walk(struct tile_walk *tw, u32 rows)
{
    u32 j;
    for (; rows; --rows) {
        for (j = 0; j < 4; ++j) STEP(tw->v[j]);
        tw->b += tw->db; tw->sb += tw->dsb; tw->c += tw->dc; tw->sr += tw->dsr;
    }
}

#if FM_HALATION_HALF
#if defined(__arm__)
void x70_halo_band_half(const struct half_band *b);
_Static_assert(__builtin_offsetof(struct half_band, weights) == 4 && __builtin_offsetof(struct half_band, wy) == 8 &&
    __builtin_offsetof(struct half_band, add) == 12 && __builtin_offsetof(struct half_band, tiles) == 16 &&
    __builtin_offsetof(struct half_band, columns) == 20 && __builtin_offsetof(struct half_band, count) == 24 &&
    __builtin_offsetof(struct half_band, rows) == 28 && __builtin_offsetof(struct half_band, stride) == 32 &&
    __builtin_offsetof(struct half_band, ny) == 36 && __builtin_offsetof(struct half_band, odd) == 40 &&
    __builtin_offsetof(struct kept_walk, fast.tile) == 12 && __builtin_offsetof(struct kept_walk, fast.tile.nx) == 60 &&
    X70_HALO_WALK_BYTES == 256, "pairs.S x70_halo_band_half");
#else
/* The model of pairs.S's x70_halo_band_half. */
static void x70_halo_band_half(const struct half_band *b)
{
    u32 k, j, i, h[32], odd = b->odd != 0;
    for (k = 0; k < b->count; ++k) {
        const struct half_kept *e = &((const struct kept_walk *)(b->tiles +
            (address)b->columns[k] * X70_HALO_WALK_BYTES))->fast;
        const struct half_tile *t = &e->tile;
        const u32 *wx = b->weights + e->wx, *wy = b->wy;
        for (j = 0; j < b->rows; ++j) {
            u32 *row = (u32 *)(b->first + e->xoff + j * b->stride), above = (j + odd) & 1;
            s32 y = (s32)wy[j];
            s32 b256 = t->a3 + t->b3 * y, db = t->a4 + t->b4 * y, r256 = t->a5 + t->b5 * y, dr = t->a6 + t->b6 * y;
            if (!above || !j) {
                /* The block's top row: this one, or the row above an odd first row. */
                s32 top = (s32)wy[(s32)j - (s32)above];
                s32 h256 = t->a1 + t->b1 * top, dh = t->a2 + t->b2 * top;
                u32 ny = b->ny + (u32)((s32)j - (s32)above) * 0x5f356495u, nx = t->nx;
                for (i = 0; i < e->pairs; ++i, nx += 2 * 0x1f123bb5u) {
                    u32 n = nx ^ ny;
                    n ^= n >> 16;
                    h[i] = ((u32)(h256 + dh * (s32)wx[2 * i]) + (n & 65535)) >> 16;
                }
            }
            for (i = 0; i < e->pairs; ++i) {
                u32 pixel = row[i], v0 = pixel & 255, v1 = (pixel >> 8) & 255;
                s32 w0 = (s32)wx[2 * i];
                u32 d0 = b->add[v0 * 256 + h[i]], d1 = b->add[v1 * 256 + h[i]], sum = d0 + d1;
                if (sum) {
                    s32 kb = (b256 + db * w0) >> 16, kr = (r256 + dr * w0) >> 16;
                    row[i] = (v0 + d0) | (v1 + d1) << 8 |
                        clip8((s32)((pixel >> 16) & 255) + (((s32)sum * kb + 256) >> 9)) << 16 |
                        clip8((s32)(pixel >> 24) + (((s32)sum * kr + 256) >> 9)) << 24;
                }
            }
        }
    }
}
#endif

/* Smoothstep interpolation, two Q8 weights per cell of r pixels (r <= 64). */
static void smooth_weights(u32 r, u32 *weights)
{
    u32 i;
    for (i = 0; i < r; ++i) {
        u32 n = (2 * i + 1) * 128 / r;
        weights[i] = (n * n * (768 - 2 * n) + 32768) >> 16;
    }
}

/* FAST: pixel rows ys..ye-1 (ys < ye, inside tile row ti and the raster) of tile row ti's lit tiles, columns
 * x0..x1-1 of them (x0 < x1, both even): row ys at `first`, its pixel x0 there, rows p->stride apart. A tile
 * is lit when one of its four cells is. With `kept` each lit tile's terms are kept there (then the band),
 * with `resume` they are already there; without, each tile runs as it is set up. Returns the tiles
 * written. */
static u32 half_tile_row(const struct x70_halo_raster *p, const struct x70_halo_tables *t, const u16 *light,
    u32 mw, u32 mh, const u32 *weights, u32 ti, u32 ys, u32 ye, unsigned char *first, u32 x0, u32 x1,
    struct walks *kept, u32 resume)
{
    u32 r = t->config.reduction, tj, last, lit = 0;
    s32 top = (s32)(ti * r) - (s32)(r / 2);             /* row of cell row ti-1's center */
    u32 y0 = ti ? ti - 1 : 0, y1 = ti < mh ? ti : mh - 1;
    const u16 zero = 0;
    struct kept_walk own;
    struct half_band b;
    b.first = first; b.weights = weights; b.wy = weights + (ys - (u32)top); b.add = &t->add[0][0];
    b.rows = ye - ys; b.stride = p->stride; b.ny = ys * 0x5f356495u;
    /* Tile tops are even (r is a multiple of 4), so an odd ys (a band split) has its block's top row ys - 1
     * in this tile: the band takes that row's light first. */
    b.odd = ys & 1;
    if (kept) {
        b.tiles = (const unsigned char *)kept->walk; b.columns = kept->h.columns;
    } else {
        b.tiles = (const unsigned char *)&own; b.columns = &zero; b.count = 1;
    }
    if (!resume) {
        if (kept)
            kept->h.lit = 0;
        last = (x1 - 1 + r / 2) / r;
        if (last > mw) last = mw;
        for (tj = (x0 + r / 2) / r; tj <= last; ++tj) {
            s32 left = (s32)(tj * r) - (s32)(r / 2);
            u32 c0 = tj ? tj - 1 : 0, c1 = tj < mw ? tj : mw - 1;
            u32 xs = left < (s32)x0 ? x0 : (u32)left, xe = left + (s32)r > (s32)x1 ? x1 : (u32)(left + (s32)r);
            u32 l00 = light[y0 * mw + c0], l01 = light[y0 * mw + c1];
            u32 l10 = light[y1 * mw + c0], l11 = light[y1 * mw + c1];
            s32 h[4], kb[4], kr[4];
            struct half_kept *e;
            if (!((l00 | l01 | l10 | l11) & 255) || xs >= xe) continue;
            ++lit;
            e = kept ? &kept->walk[tj].fast : &own.fast;
            h[0] = l00 & 255; h[1] = l01 & 255; h[2] = l10 & 255; h[3] = l11 & 255;
            kb[0] = t->tint[l00 >> 8][0]; kb[1] = t->tint[l01 >> 8][0];
            kb[2] = t->tint[l10 >> 8][0]; kb[3] = t->tint[l11 >> 8][0];
            kr[0] = t->tint[l00 >> 8][1]; kr[1] = t->tint[l01 >> 8][1];
            kr[2] = t->tint[l10 >> 8][1]; kr[3] = t->tint[l11 >> 8][1];
            e->tile.a1 = h[0] * 65536; e->tile.b1 = (h[2] - h[0]) * 256;
            e->tile.a2 = (h[1] - h[0]) * 256; e->tile.b2 = (h[3] - h[2]) - (h[1] - h[0]);
            e->tile.a3 = kb[0] * 65536 + 32768; e->tile.b3 = (kb[2] - kb[0]) * 256;
            e->tile.a4 = (kb[1] - kb[0]) * 256; e->tile.b4 = (kb[3] - kb[2]) - (kb[1] - kb[0]);
            e->tile.a5 = kr[0] * 65536 + 32768; e->tile.b5 = (kr[2] - kr[0]) * 256;
            e->tile.a6 = (kr[1] - kr[0]) * 256; e->tile.b6 = (kr[3] - kr[2]) - (kr[1] - kr[0]);
            /* Coordinate hash: no mutable random state, so range/core splits produce identical pixels. */
            e->tile.nx = xs * 0x1f123bb5u;
            e->xoff = (xs - x0) * 2;
            e->pairs = (xe - xs) >> 1;
            e->wx = xs - (u32)left;
            if (kept)
                kept->h.columns[kept->h.lit++] = (u16)tj;
            else
                x70_halo_band_half(&b);
        }
        if (!kept)
            return lit;
    }
    b.count = kept->h.lit;
    if (b.count)
        x70_halo_band_half(&b);
    return b.count;
}
#endif

/* Pixel rows ys..ye-1 (ys < ye, inside tile row ti and the raster) of tile row ti's lit tiles, columns
 * x0..x1-1 of them (x0 < x1, both even): row ys at `first`, its pixel x0 there, rows p->stride apart.
 * With `kept`, the lit tile columns and each lit tile's walk are kept there, each left where its last
 * band stopped; with `resume` they are already there, as walked to a row at or above ys. Returns the
 * tiles written. */
static u32 composite_tile_row(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const u16 *light, u32 mw, u32 mh, struct composite_setup *s, u32 ti, u32 ys, u32 ye, unsigned char *first,
    u32 x0, u32 x1, struct walks *kept, u32 resume, u32 up)
{
    u32 r = t->config.reduction, tj, last, lit = 0, i, j, pairs;
    s32 top = (s32)(ti * r) - (s32)(r / 2);             /* row of cell row ti-1's center */
    u32 first_row = top > 0 ? (u32)top : 0;             /* the tile row's first raster row */
    const u16 *rows[5];
    struct kept_walk *walks = kept ? kept->walk : 0, own, *k;
    struct tile_walk *tw;
    if (resume) {
        for (i = 0; i < kept->h.lit; ++i) {
            k = &walks[kept->h.columns[i]];
            /* On downward from the last band's last row: its walk as its rows left it, in place. Anything
             * else (on upward, or a band stolen from above): the tile row's walk at its first raster row,
             * copied and stepped down to this band's first row (the forward differences cannot go back). */
            tw = &k->last;
            if (up) {
                *tw = k->head;
                step_walk(tw, ys - first_row);
            } else
                step_walk(tw, ys - k->bottom);
            tw->yh = ys * 0x5f356495u;
            TILE_LOOP(s, t, (u32 *)(first + (k->xs - x0) * 2), p->stride, ye - ys, k->pairs, tw);
            k->bottom = ye;
        }
        return kept->h.lit;
    }
    for (i = 0; i < 5; ++i) {
        s32 cy = (s32)ti - 2 + (s32)i;
        rows[i] = light + (cy < 0 ? 0 : cy >= (s32)mh ? mh - 1 : (u32)cy) * mw;
    }
    last = (x1 - 1 + r / 2) / r;                        /* tile column tj holds pixels tj r - r/2 .. */
    if (last > mw) last = mw;
    if (kept)
        kept->h.lit = 0;
    for (tj = (x0 + r / 2) / r; tj <= last; ++tj) {
        s32 left = (s32)(tj * r) - (s32)(r / 2);
        u32 xs = left < (s32)x0 ? x0 : (u32)left, xe = left + (s32)r > (s32)x1 ? x1 : (u32)(left + (s32)r);
        u32 col[5], any = 0;
        k = walks ? &walks[tj] : &own;
        tw = &k->head;                                 /* built for the tile row's first raster row */
        for (i = 0; i < 5; ++i) {
            s32 cx = (s32)tj - 2 + (s32)i;
            col[i] = cx < 0 ? 0 : cx >= (s32)mw ? mw - 1 : (u32)cx;
        }
        for (i = 0; i < 4; ++i)
            any |= rows[i][col[0]] | rows[i][col[1]] | rows[i][col[2]] | rows[i][col[3]];
        if (!(any & 255) || xs >= xe) continue;
        ++lit;
        {
            /* Luma: each cell row's walk along it, then each difference k walked down the tile. */
            s32 h[4][4], edge[5][4], corner[2][4];
            const s32 *w0;
            u32 step;
            if (!s->ready)
                composite_setup(s, r);
            w0 = s->w0;
            step = s->step;
            for (i = 0; i < 4; ++i) {
                const u16 *c = rows[i];
                walk_across(h[i], s->across, (s32)(c[col[0]] & 255) << 8, (s32)(c[col[1]] & 255) << 8,
                    (s32)(c[col[2]] & 255) << 8, (s32)(c[col[3]] & 255) << 8);
            }
            for (j = 0; j < 4; ++j)
                walk_down_fast(tw->v[j], s->down, carried(h[0][j], s->carry[j]), carried(h[1][j], s->carry[j]),
                    carried(h[2][j], s->carry[j]), carried(h[3][j], s->carry[j]));
            /* Color: each cell's Cb, Cr; per cell row at this tile's first column and the next's (Q8),
             * then the corners (Q16): corner[0] at the tile's first row, [1] at the next tile row's, each
             * Cb here, Cb next, Cr here, Cr next. */
            for (i = 0; i < 5; ++i) {
                const u16 *c = rows[i];
                const short *k0 = t->tint[c[col[0]] >> 8], *k1 = t->tint[c[col[1]] >> 8],
                    *k2 = t->tint[c[col[2]] >> 8], *k3 = t->tint[c[col[3]] >> 8], *k4 = t->tint[c[col[4]] >> 8];
                short own[5][2];
                if (t->config.tint == X70_HALO_TINT_CELLS) {
                    const short *cb = s->cb + (c - light), *cr = s->cr + (c - light);
                    for (j = 0; j < 5; ++j) {
                        own[j][0] = cb[col[j]];
                        own[j][1] = cr[col[j]];
                    }
                    k0 = own[0]; k1 = own[1]; k2 = own[2]; k3 = own[3]; k4 = own[4];
                }
                s32 a0 = w0[0], a1 = w0[1], a2 = w0[2], a3 = w0[3];
                edge[i][0] = k0[0] * a0 + k1[0] * a1 + k2[0] * a2 + k3[0] * a3;
                edge[i][1] = k1[0] * a0 + k2[0] * a1 + k3[0] * a2 + k4[0] * a3;
                edge[i][2] = k0[1] * a0 + k1[1] * a1 + k2[1] * a2 + k3[1] * a3;
                edge[i][3] = k1[1] * a0 + k2[1] * a1 + k3[1] * a2 + k4[1] * a3;
            }
            for (i = 0; i < 2; ++i)
                for (j = 0; j < 4; ++j)
                    corner[i][j] = edge[i][j] * w0[0] + edge[i + 1][j] * w0[1] + edge[i + 2][j] * w0[2] +
                        edge[i + 3][j] * w0[3];
            /* Bilinear: the start and the per-pair step of each row, each stepped down the rows. */
            tw->b = corner[0][0]; tw->c = corner[0][2];
            tw->sb = (s32)(((s64)(corner[0][1] - corner[0][0]) * step) >> 15);
            tw->sr = (s32)(((s64)(corner[0][3] - corner[0][2]) * step) >> 15);
            tw->db = (s32)(((s64)(corner[1][0] - corner[0][0]) * step) >> 16);
            tw->dc = (s32)(((s64)(corner[1][2] - corner[0][2]) * step) >> 16);
            tw->dsb = (s32)(((s64)((s32)(((s64)(corner[1][1] - corner[1][0]) * step) >> 15) - tw->sb) * step) >> 16);
            tw->dsr = (s32)(((s64)((s32)(((s64)(corner[1][3] - corner[1][2]) * step) >> 15) - tw->sr) * step) >> 16);
            /* The frame's top edge: half a tile. */
            step_walk(tw, first_row - (u32)top);
            tw->carry[0] = s->carry[1]; tw->carry[1] = s->carry[2]; tw->carry[2] = s->carry[3];
            tw->skip = (xs - (u32)left) >> 1;
            tw->xh = xs * 0x1f123bb5u;
        }
        k->xs = xs;
        k->pairs = pairs = (xe - xs + 1) >> 1;
        if (walks)
            kept->h.columns[kept->h.lit++] = (u16)tj;
        tw = &k->last;                                 /* the head stays for bands that start above */
        *tw = k->head;
        step_walk(tw, ys - first_row);
        tw->yh = ys * 0x5f356495u;
        TILE_LOOP(s, t, (u32 *)(first + (xs - x0) * 2), p->stride, ye - ys, pairs, tw);
        k->bottom = ye;
    }
    return lit;
}
SMALL int x70_halo_composite(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 first, u32 count)
{
    u32 mw, mh, r, ti, lit = 0;
    struct composite_setup s;
    int status = x70_halo_cells(p, t, &mw, &mh);
#if FM_HALATION_HALF
    u32 weights[64];
#endif
    if (status) return status;
    if ((status = workspace_valid(p, t, w, mw * mh, mw))) return status;
    if (first > mh + 1 || count > mh + 1 - first) return EINVAL_RESULT;
    r = t->config.reduction;
    composite_begin(&s, t, w);
#if FM_HALATION_HALF
    if (t->config.half)
        smooth_weights(r, weights);
#endif
    for (ti = first; ti < first + count; ++ti) {
        s32 top = (s32)(ti * r) - (s32)(r / 2);
        u32 ys = top < 0 ? 0 : (u32)top, ye = top + (s32)r > (s32)p->height ? p->height : (u32)(top + (s32)r);
        if (ys >= ye)
            continue;
#if FM_HALATION_HALF
        if (t->config.half)
            lit += half_tile_row(p, t, w->plane[2], mw, mh, weights, ti, ys, ye, p->data + ys * p->stride, 0,
                p->width, 0, 0);
        else
#endif
            lit += composite_tile_row(p, t, w->plane[2], mw, mh, &s, ti, ys, ye, p->data + ys * p->stride, 0,
                p->width, 0, 0, 0);
    }
    return (int)lit;
}

int x70_halo_composite_rows(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 y, u32 count, unsigned char *rows, u32 x0, u32 x1, unsigned int *kept)
{
    u32 mw, mh, r, ti, last, lit = 0, bytes;
    struct composite_setup s;
#if FM_HALATION_HALF
    u32 weights[64];
#endif
    struct walks *k = (struct walks *)kept;
    int status = x70_halo_cells(p, t, &mw, &mh);
    if (status) return status;
    if ((status = workspace_valid(p, t, w, mw * mh, mw))) return status;
    if (y > p->height || count > p->height - y || !rows || ((address)rows & 3) || ((x0 | x1) & 1) || x0 > x1 ||
        x1 > p->width || ((address)kept & 3)) return EINVAL_RESULT;
    if (!count || x0 == x1) return 0;
    bytes = (count - 1) * p->stride + (x1 - x0) * 2;
    if ((address)rows > ~(address)0 - bytes || overlap((address)rows, bytes, (address)w->plane[2], mw * mh * 2) ||
        overlap((address)rows, bytes, (address)t, sizeof(*t)) ||
        (k && (overlap((address)k, X70_HALO_WALKS_BYTES(mw), (address)rows, bytes) ||
               overlap((address)k, X70_HALO_WALKS_BYTES(mw), (address)w->plane[2], mw * mh * 2) ||
               overlap((address)k, X70_HALO_WALKS_BYTES(mw), (address)t, sizeof(*t))))) return EINVAL_RESULT;
    r = t->config.reduction;
    composite_begin(&s, t, w);
#if FM_HALATION_HALF
    if (t->config.half)
        smooth_weights(r, weights);
#endif
    last = (y + count - 1 + r / 2) / r;
    for (ti = (y + r / 2) / r; ti <= last; ++ti) {
        s32 top = (s32)(ti * r) - (s32)(r / 2);
        u32 ys = top < (s32)y ? y : (u32)top;
        u32 ye = top + (s32)r > (s32)(y + count) ? y + count : (u32)(top + (s32)r);
        u32 resume = 0, up = 0;
#if FM_HALATION_HALF
        u32 row = t->config.half ? (ti + 1) | 0x80000000u : ti + 1;
        if (t->config.half)
            /* FAST: the tile row's lit tiles and their terms, set up by any band of it. */
            lit += half_tile_row(p, t, w->plane[2], mw, mh, weights, ti, ys, ye, rows + (ys - y) * p->stride, x0,
                x1, k, k && k->h.tile_row == row && k->h.x0 == x0 && k->h.x1 == x1);
        else
#else
        u32 row = ti + 1;
#endif
        {
            if (k && k->h.tile_row == row && k->h.x0 == x0 && k->h.x1 == x1 && k->h.lit) {
                /* On downward from the last band's last row; else from the tile row's first row. */
                resume = 1;
                up = ys < k->walk[k->h.columns[0]].bottom;
            }
            lit += composite_tile_row(p, t, w->plane[2], mw, mh, &s, ti, ys, ye, rows + (ys - y) * p->stride, x0,
                x1, k, resume, up);
        }
        if (k) {
            k->h.tile_row = row; k->h.x0 = x0; k->h.x1 = x1;
        }
    }
    return (int)lit;
}

int x70_halo_lit_bounds(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 *bounds)
{
    u32 mw, mh, r, x, y, cx0, cx1, cy0, cy1, lit = 0;
    const u16 *light;
    int status = x70_halo_cells(p, t, &mw, &mh);
    if (status) return status;
    if ((status = workspace_valid(p, t, w, mw * mh, mw))) return status;
    if (!bounds || ((address)bounds & 3)) return EINVAL_RESULT;
    light = w->plane[2];
    cx0 = mw; cx1 = 0; cy0 = mh; cy1 = 0;
    for (y = 0; y < mh; ++y)
        for (x = 0; x < mw; ++x)
            if (light[y * mw + x] & 255) {
                ++lit;
                if (x < cx0) cx0 = x;
                if (x >= cx1) cx1 = x + 1;
                if (y < cy0) cy0 = y;
                cy1 = y + 1;
            }
    if (!lit) return 0;
    /* Tile t takes cells t-2..t+1 (in frame) each way: tiles c0-1..c1 reach the lit cells [c0, c1), their
     * pixels from (c0-1) r - r/2 to (c1+1) r + r/2. */
    r = t->config.reduction;
    bounds[0] = cx0 > 1 ? (cx0 - 1) * r - r / 2 : 0;
    bounds[1] = cy0 > 1 ? (cy0 - 1) * r - r / 2 : 0;
    bounds[2] = (cx1 + 1) * r + r / 2 < p->width ? (cx1 + 1) * r + r / 2 : p->width;
    bounds[3] = (cy1 + 1) * r + r / 2 < p->height ? (cy1 + 1) * r + r / 2 : p->height;
    return (int)lit;
}

int x70_halo_process(const struct x70_halo_raster *p, const struct x70_halo_tables *t,
    const struct x70_halo_workspace *w, u32 *accumulators)
{
    u32 mw, mh;
    int status = x70_halo_cells(p, t, &mw, &mh), lit;
    if (status) return status;
    if (!t->config.gain) return 0;
    if ((status = x70_halo_extract(p, t, w, 0, mh, accumulators))) return status;
    if ((lit = x70_halo_mask(p, t, w)) <= 0) return lit;
    status = x70_halo_composite(p, t, w, 0, mh + 1);
    return status < 0 ? status : lit;
}
