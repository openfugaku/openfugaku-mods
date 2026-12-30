/* Integer implementation of the light model in Fuji Xcape 8a8e7682,
 * tools/cine/cine_ref.py. Two cell grids share storage between extraction,
 * separable blur and peak finding. No thread, heap or persistent state. */
#include "fm_halation_disc.h"
#include "fm_color.h"
#include "curves.h"

enum { CELL = 24, ONE = 4096, EDGE = ONE / 5 };

struct disc {
    unsigned int width, height, cols, rows;
    uint16_t linear[511], knee[1025], falloff[1025];
    uint32_t logarithm[257];
    uint16_t grid[];
};

unsigned int FM_Disc_bytes(unsigned int width, unsigned int height)
{
    if (width < CELL || height < CELL || (width & 1) || width > 8192 || height > 8192)
        return 0;
    return sizeof(struct disc) + 4 * (width / CELL) * (height / CELL);
}

static unsigned int square_root(unsigned int n)
{
    unsigned int r = 0;
    for (unsigned int bit = 1u << 30; bit; bit >>= 2) {
        if (n >= r + bit) {
            n -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
    }
    return r;
}

static void curves(struct disc *d)
{
    /* Gamma 2.2 at whole codes and half-code rounding boundaries. */
    d->linear[0] = 0;
    int max_log = log2_q24(510);
    for (int i = 1; i <= 510; ++i)
        d->linear[i] = exp2_q16((int64_t)(log2_q24(i) - max_log) * 11 / 5);
    for (int i = 0; i <= 256; ++i)
        d->logarithm[i] = log2_q24(256 + i) - (8 << 24);
    for (int i = 0; i <= 1024; ++i) {
        /* exp(-4x), x in increments of 1/256. */
        d->knee[i] = exp2_q16(-378194 * i);
        /* Smooth the outer 45% of a disc. The index is squared radius. */
        unsigned int t = ((ONE - square_root(i << 14)) * 20 + 4) / 9;
        if (t > ONE)
            t = ONE;
        d->falloff[i] = ((uint64_t)t * t * (3 * ONE - 2 * t) + (1 << 23)) >> 24;
    }
}

static unsigned int ramp(unsigned int x, unsigned int low, unsigned int high)
{
    if (x <= low)
        return 0;
    if (x >= high)
        return 65536;
    unsigned int f = ((x - low) << 16) / (high - low);
    return (f * f) >> 16;
}

/* Distribute the mean of 16 samples according to their intensity centroid.
 * Offset units are 1/48 of a cell, measured at the center of each pixel. */
static void extract(struct disc *d, const struct x70_halo_raster *f)
{
    unsigned int weights[31];
    for (unsigned int i = 0; i < 31; ++i) {
        unsigned int l = d->linear[2 * (225 + i)];
        weights[i] = ramp(l, d->linear[476], 65535) +
                     3 * ramp(l, d->linear[450], d->linear[476]) / 20;
    }
    for (unsigned int i = 0; i < d->cols * d->rows; ++i)
        d->grid[i] = 0;
    for (unsigned int y = 0; y < d->rows; ++y)
        for (unsigned int x = 0; x < d->cols; ++x) {
            int total = 0, sx = 0, sy = 0;
            for (int j = 3; j < CELL; j += 6) {
                const uint8_t *row = f->data + (y * CELL + j) * f->stride + x * CELL * 2;
                for (int i = 3; i < CELL; i += 6) {
                    int v = row[2 * i - 1];
                    if (v <= 225)
                        continue;
                    int w = weights[v - 225];
                    total += w;
                    sx += (2 * i - 23) * w;
                    sy += (2 * j - 23) * w;
                }
            }
            if (!total)
                continue;
            unsigned int fx = (int64_t)(sx < 0 ? -sx : sx) * 1024 / (48 * total);
            unsigned int fy = (int64_t)(sy < 0 ? -sy : sy) * 1024 / (48 * total);
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i) {
                    unsigned int u = x + (sx < 0 ? -i : i), v = y + (sy < 0 ? -j : j);
                    if (u < d->cols && v < d->rows) {
                        uint64_t mass = (uint64_t)total * (i ? fx : 1024 - fx) * (j ? fy : 1024 - fy);
                        d->grid[v * d->cols + u] += (mass + (1 << 25)) >> 26;
                    }
                }
        }
}

/* Normalized Gaussian with sigma 1.25 cells in Q16. Tap six rounds to zero. */
static unsigned int blur(const uint16_t *line, unsigned int step, unsigned int i, unsigned int count)
{
    static const uint16_t weights[] = {20918, 15188, 5815, 1174, 125, 7};
    unsigned int sum = line[i * step] * weights[0];
    for (unsigned int k = 1; k <= 5; ++k) {
        if (i >= k)
            sum += line[(i - k) * step] * weights[k];
        if (i + k < count)
            sum += line[(i + k) * step] * weights[k];
    }
    return (sum + 32768) >> 16;
}

static unsigned int exposure(unsigned int mass, unsigned int tier)
{
    if (!mass)
        return 0;
    /* The grid is Q14. Undo the Gaussian normalization by 2*pi*sigma^2,
     * apply the 3/4 power and scale by 1, 1.35 or 1.70. Return Q12. */
    int log = (log2_q24(mass) - (14 << 24) + 55286838) * 3 / 4;
    unsigned int base = exp2_q16(log - (4 << 24));
    unsigned int h = (base * (65 + 35 * tier) + 50) / 100;
    return h > 65535 ? 65535 : h;
}

int FM_Disc_analyze(const struct x70_halo_raster *f, unsigned int tier, void *scratch, unsigned int bytes)
{
    if (!f || !f->data || !scratch || ((uintptr_t)scratch & 3) || tier < 1 || tier > 3)
        return -1;
    unsigned int needed = FM_Disc_bytes(f->width, f->height);
    if (!needed || needed > bytes || f->stride < 2 * f->width || f->stride > UINT32_MAX / f->height)
        return -1;
    uintptr_t a = (uintptr_t)f->data, b = (uintptr_t)scratch;
    if (a <= b ? b - a < f->stride * f->height : a - b < needed)
        return -1;
    struct disc *d = scratch;
    d->width = f->width;
    d->height = f->height;
    unsigned int w = d->cols = f->width / CELL, h = d->rows = f->height / CELL;
    uint16_t *light = d->grid, *peak = light + w * h;
    curves(d);
    extract(d, f);
    for (unsigned int y = 0; y < h; ++y)
        for (unsigned int x = 0; x < w; ++x)
            peak[y * w + x] = blur(light + y * w, 1, x, w);
    int lit = 0;
    for (unsigned int y = 0; y < h; ++y)
        for (unsigned int x = 0; x < w; ++x) {
            unsigned int v = exposure(blur(peak + x, w, y, h), tier);
            light[y * w + x] = v;
            lit += v > EDGE;
        }
    if (!lit)
        return 0;
    /* Maximum inside the circular neighborhood of radius four. */
    for (unsigned int y = 0; y < h; ++y)
        for (unsigned int x = 0; x < w; ++x) {
            unsigned int best = 0;
            for (int j = -4; j <= 4; ++j)
                if (y + j < h)
                    for (int i = -4; i <= 4; ++i)
                        if (i * i + j * j <= 16 && x + i < w) {
                            unsigned int v = light[(y + j) * w + x + i];
                            if (best < v)
                                best = v;
                        }
            peak[y * w + x] = best;
        }
    return lit;
}
/* The two cell fields are bilinear at pixel centers. Clamp the tails to
 * the last complete cell, including any partial sensor row or column. */
struct axis { unsigned int first, next, weight; };

static struct axis position(unsigned int i, unsigned int count)
{
    unsigned int n = i < CELL / 2 ? 0 : 2 * i + 1 - CELL;
    unsigned int k = n / (2 * CELL);
    if (k >= count - 1)
        return (struct axis){count - 1, count - 1, 0};
    return (struct axis){k, k + 1, n % (2 * CELL)};
}

static unsigned int interpolate(const uint16_t *p, struct axis x, struct axis y)
{
    unsigned int a = p[y.first + x.first] * (48 - x.weight) + p[y.first + x.next] * x.weight;
    unsigned int b = p[y.next + x.first] * (48 - x.weight) + p[y.next + x.next] * x.weight;
    return (a * (48 - y.weight) + b * y.weight + 1152) / 2304;
}

static unsigned int logarithm(const struct disc *d, unsigned int value)
{
    unsigned int e = 31 - __builtin_clz(value);
    unsigned int n = (value << (16 - e)) - 65536;
    unsigned int i = n >> 8;
    return (e << 24) + d->logarithm[i] +
        (((d->logarithm[i + 1] - d->logarithm[i]) * (n & 255)) >> 8);
}

static unsigned int light_at(const struct disc *d, struct axis x, struct axis y)
{
    unsigned int h = interpolate(d->grid, x, y);
    if (h <= EDGE)
        return 0;
    unsigned int peak = interpolate(d->grid + d->rows * d->cols, x, y);
    if (peak <= h)
        return h;
    unsigned int a = logarithm(d, peak);
    unsigned int radius = ((uint64_t)(a - logarithm(d, h)) << 10) / (a - logarithm(d, EDGE));
    return (h * d->falloff[radius] + ONE / 2) / ONE;
}

/* Compress added light above 0.75 without darkening the original pixel. */
static unsigned int shoulder(const struct disc *d, unsigned int v)
{
    if (v <= 49152)
        return v;
    unsigned int excess = v - 49152;
    if (excess >= 4 * 65536)
        return 65536;
    unsigned int i = excess >> 8, t = excess & 255;
    return 65536 - ((d->knee[i] * (256 - t) + d->knee[i + 1] * t + 512) >> 10);
}

static int increase(const struct disc *d, unsigned int code, unsigned int amount)
{
    if (!amount)
        return 0;
    unsigned int v = d->linear[2 * code];
    unsigned int target = v + shoulder(d, v + amount) - shoulder(d, v);
    unsigned int low = code, high = 255;
    while (low < high) {
        unsigned int mid = (low + high + 1) / 2;
        if (target >= d->linear[2 * mid - 1])
            low = mid;
        else
            high = mid - 1;
    }
    return low - code;
}

/* Convert only the change in RGB to YCbCr. A pixel outside the disc
 * contributes no chroma change to its lit neighbor. */
static void illuminate(const struct disc *d, uint8_t *pair, unsigned int first, unsigned int second)
{
    int cb = 0, cr = 0;
    for (unsigned int k = 0; k < 2; ++k) {
        unsigned int h = k ? second : first;
        if (!h)
            continue;
        struct fm_color_rgb8 rgb = fm_color_ycbcr_to_rgb601(pair[k], pair[2], pair[3]);
        unsigned int v = h < 3 * ONE ? h : 3 * ONE;
        int r = increase(d, rgb.red, h * 16);
        int g = increase(d, rgb.green, ((uint64_t)v * v * 6 + 12800) / 25600);
        int b = increase(d, rgb.blue, ((uint64_t)v * v * v * 3 + 104857600) / 209715200);
        pair[k] = FM_COLOR_CLAMP8(pair[k] + ((19595 * r + 38470 * g + 7471 * b + 32768) >> 16));
        cb += -11058 * r - 21710 * g + 32768 * b;
        cr += 32768 * r - 27439 * g - 5329 * b;
    }
    pair[2] = FM_COLOR_CLAMP8(pair[2] + ((cb + 65536) >> 17));
    pair[3] = FM_COLOR_CLAMP8(pair[3] + ((cr + 65536) >> 17));
}

void FM_Disc_render(const struct x70_halo_raster *f, const void *scratch,
                    unsigned int top, unsigned int rows)
{
    const struct disc *d = scratch;
    if (!f || !d || !f->data || d->width != f->width || d->height != f->height ||
        top > f->height || rows > f->height - top || f->stride < 2 * f->width ||
        !d->rows || !d->cols || f->stride > UINT32_MAX / f->height)
        return;
    for (unsigned int j = top; j < top + rows; ++j) {
        struct axis y = position(j, d->rows);
        y.first *= d->cols;
        y.next *= d->cols;
        uint8_t *row = f->data + j * f->stride;
        for (unsigned int i = 0; i < f->width;) {
            struct axis x = position(i, d->cols);
            unsigned int end = x.first == x.next ? f->width : (x.first + 1) * CELL + CELL / 2;
            if (d->grid[y.first + x.first] <= EDGE && d->grid[y.first + x.next] <= EDGE &&
                d->grid[y.next + x.first] <= EDGE && d->grid[y.next + x.next] <= EDGE) {
                i = end;
                continue;
            }
            for (; i < end; i += 2) {
                unsigned int a = light_at(d, position(i, d->cols), y);
                unsigned int b = light_at(d, position(i + 1, d->cols), y);
                if (a || b)
                    illuminate(d, row + 2 * i, a, b);
            }
        }
    }
}
