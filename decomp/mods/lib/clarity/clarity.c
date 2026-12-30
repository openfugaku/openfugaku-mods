/* Clarity on packed Y0 Y1 Cb Cr rasters; see include/x70_clarity.h. */
#include "x70_clarity.h"

/* recfClarityStill's weight: s = 10 |value|, trunc(s i / 10) for i 0..10, s for 11..112,
 * trunc(s (255 - i) / 143) above. */
#define STRENGTH_PER_LEVEL 10
#define WEIGHT_RAMP 10
#define WEIGHT_FLAT_END 112
/* CreateBaseMap's threshold (cfg 0x1dc3b) and TopicalTone's knee (CLST v3 / v4) in luma codes. */
#define EDGE_THRESHOLD 100
#define KNEE 20
/* The edge map in Q8: 128 a sample below the threshold, 255 above; four samples a cell. */
#define MAP_LOW 128u
#define MAP_STEP (((255u - MAP_LOW) << 8) / 4u)
static int gain_of(int value, int y)
{
    int s = (value < 0 ? -value : value) * STRENGTH_PER_LEVEL;
    int w = y <= WEIGHT_RAMP ? s * y / WEIGHT_RAMP : y <= WEIGHT_FLAT_END ? s :
            s * (255 - y) / (255 - WEIGHT_FLAT_END);
    return value < 0 ? -w : w;
}

int x70_clarity_gains(int value, int gain[256])
{
    int y;
    if (value < X70_CLARITY_MIN || value > X70_CLARITY_MAX)
        return -22;
    for (y = 0; y < 256; ++y)
        gain[y] = gain_of(value, y);
    return 0;
}

/* Only the rows up to s = 10 |value| are filled: no weight is larger. This runs inside the still pass on the
 * compression task (0x1b, 3,072 bytes of stack). */
int x70_clarity_table(int value, struct x70_clarity_shot *shot)
{
    int i, r, s = (value < 0 ? -value : value) * STRENGTH_PER_LEVEL;
    if (value < X70_CLARITY_MIN || value > X70_CLARITY_MAX)
        return -22;
    /* 0.9 i codes is 9 i / 10; the knee halves it beyond 20 codes, so z / 20 codes with z = 18 i up to
     * 9 |i| = 200 and 9 i +- 200 beyond. The correction is trunc(w z / 2560), on magnitudes. */
    for (r = 0; r <= s; ++r)
        for (i = -256; i < 256; ++i) {
            int m = 9 * (i < 0 ? -i : i), z = m <= 10 * KNEE ? 2 * m : m + 10 * KNEE;
            int c = r * z / (20 << 7);
            shot->table[r][i + 256] = (signed char)((i < 0) != (value < 0) ? -c : c);
        }
    /* trunc(w 18 |i| / 2560) is 0 for every |w| <= s while 18 |i| s < 2560 (|i| <= 14 is inside the knee). */
    shot->quiet = s ? 2559u / (18u * (unsigned int)s) : 255u;
    return 0;
}

void x70_clarity_gray(int value, struct x70_clarity_shot *shot)
{
    int y, b;
    for (y = 0; y < 256; ++y) {
        int w = gain_of(value, y + (int)shot->tone_base < 255 ? y + (int)shot->tone_base : 255);
        const signed char *row = shot->table[w < 0 ? -w : w] + 256 + y;
        for (b = 0; b < 256; ++b) {
            int v = y + row[-b];
            shot->gray[b][y] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    }
}

int x70_clarity_prepare(int value, struct x70_clarity_shot *shot)
{
    if (x70_clarity_table(value, shot))
        return -22;
    x70_clarity_gray(value, shot);
    return 0;
}

int x70_clarity_shift(unsigned int width, unsigned int height, unsigned int *shift)
{
    unsigned int s;
    if (!width || (width & 1) || width > X70_CLARITY_MAX_WIDTH || !height || height > X70_CLARITY_MAX_HEIGHT)
        return -22;
    for (s = 2; s <= 5; ++s) {
        unsigned int cell = 1u << s;
        if ((width + cell - 1) >> s <= X70_CLARITY_MAX_COLUMNS && (height + cell - 1) >> s <= X70_CLARITY_MAX_ROWS) {
            *shift = s;
            return 0;
        }
    }
    return -22;
}

static unsigned int clamp_index(int i, unsigned int n)
{
    return i < 0 ? 0 : (unsigned int)i >= n ? n - 1 : (unsigned int)i;
}

/* One box blur of radius r (2r + 1 taps, replicated borders) of the n entries
 * `step` apart at src into n contiguous entries at dst, normalized and rounded. */
static void box_line(const unsigned short *src, unsigned int step, unsigned short *dst, unsigned int n, int r)
{
    unsigned int sum = 0, i;
    int t;
    /* (sum + r) / (2r + 1) as a multiply by ceil(2^32 / (2r + 1)): exact while
     * the numerator times the divisor stays below 2^32 (at most 65535 * 33 * 33). */
    unsigned int reciprocal = 0xffffffffu / (unsigned int)(2 * r + 1) + 1;
    unsigned int lead = (unsigned int)r < n ? (unsigned int)r : n, tail;
    for (t = -r; t <= r; ++t)
        sum += src[clamp_index(t, n) * step];
    /* The window clamps at the start before entry r and at the end from
     * entry n - r - 1 on; the entries between read both taps directly. */
    tail = n > (unsigned int)r + 1 ? n - (unsigned int)r - 1 : 0;
    if (tail < lead)
        tail = lead;
    for (i = 0; i < lead; ++i) {
        dst[i] = (unsigned short)(((unsigned long long)(sum + (unsigned int)r) * reciprocal) >> 32);
        sum += src[clamp_index((int)i + r + 1, n) * step];
        sum -= src[clamp_index((int)i - r, n) * step];
    }
    if (i < tail) {
        const unsigned short *ahead = src + (i + (unsigned int)r + 1) * step, *behind = src + (i - (unsigned int)r) * step;
        for (; i < tail; ++i, ahead += step, behind += step) {
            dst[i] = (unsigned short)(((unsigned long long)(sum + (unsigned int)r) * reciprocal) >> 32);
            sum += *ahead;
            sum -= *behind;
        }
    }
    for (; i < n; ++i) {
        dst[i] = (unsigned short)(((unsigned long long)(sum + (unsigned int)r) * reciprocal) >> 32);
        sum += src[clamp_index((int)i + r + 1, n) * step];
        sum -= src[clamp_index((int)i - r, n) * step];
    }
}

/* One separable box blur of `plane` in place, a line at a time. */
static void box(unsigned short *plane, unsigned int columns, unsigned int rows, int r)
{
    unsigned short line[X70_CLARITY_MAX_COLUMNS];
    unsigned int i, j;
    for (i = 0; i < rows; ++i) {
        box_line(plane + i * columns, 1, line, columns, r);
        for (j = 0; j < columns; ++j)
            plane[i * columns + j] = line[j];
    }
    for (i = 0; i < columns; ++i) {
        box_line(plane + i, columns, line, rows, r);
        for (j = 0; j < rows; ++j)
            plane[j * columns + i] = line[j];
    }
}

void x70_clarity_blur_radii(unsigned int variance, unsigned int shift, unsigned int zoom, unsigned int radii[3])
{
    /* Three boxes of radii a, b, c add (a (a + 1) + b (b + 1) + c (c + 1)) / 3 cells squared; the cell mean and
     * the bilinear interpolation add 1/4. The target sum is so 3 variance (zoom / cell)^2 - 3/4 (Q24, zoom
     * Q12). Of the radii (each 0..R, largest first) whose sum comes within 1/32 of the target of the nearest,
     * take the most even (smallest a - c), then the nearest. */
    unsigned int R = 256u >> shift, a, b, c, pass, spread = ~0u;
    unsigned long long scaled = (3ull * variance * zoom * zoom) >> (2 * shift);
    unsigned long long target = scaled > (3ull << 22) ? scaled - (3ull << 22) : 0;
    unsigned long long best = ~0ull, limit = 0;
    radii[0] = radii[1] = radii[2] = 0;
    for (pass = 0; pass < 2; ++pass) {
        for (a = R + 1; a-- > 0;)
            for (b = a + 1; b-- > 0;)
                for (c = b + 1; c-- > 0;) {
                    unsigned long long sum = ((unsigned long long)(a * (a + 1) + b * (b + 1) + c * (c + 1))) << 24;
                    unsigned long long error = sum > target ? sum - target : target - sum;
                    if (!pass) {
                        if (error < best)
                            best = error;
                    } else if (error <= limit && (a - c < spread || (a - c == spread && error < best))) {
                        spread = a - c;
                        best = error;
                        radii[0] = a;
                        radii[1] = b;
                        radii[2] = c;
                    }
                }
        limit = best + target / 32;
    }
}

/* `plane` blurred in place to sigma squared `variance` pixels. */
static void blur(unsigned short *plane, const struct x70_clarity_shot *shot, unsigned int variance, unsigned int zoom)
{
    unsigned int radii[3], pass;
    x70_clarity_blur_radii(variance, shot->shift, zoom, radii);
    for (pass = 0; pass < 3; ++pass)
        if (radii[pass])
            box(plane, shot->columns, shot->rows, (int)radii[pass]);
}

/* acc plus the two luma codes of a packed word. */
static inline unsigned int luma_pair(unsigned int acc, unsigned int w)
{
#ifdef __arm__
    unsigned int luma = w & 0xffffu;
    __asm__("usada8 %0, %1, %2, %0" : "+r"(acc) : "r"(luma), "r"(0));
    return acc;
#else
    return acc + (w & 255u) + (w >> 8 & 255u);
#endif
}

/* acc plus the luma codes of two packed words: their low halves packed
 * into one word, summed in one step. */
static inline unsigned int luma_pairs(unsigned int acc, unsigned int a, unsigned int b)
{
#ifdef __arm__
    unsigned int lumas;
    __asm__("pkhbt %0, %1, %2, lsl #16" : "=r"(lumas) : "r"(a), "r"(b));
    __asm__("usada8 %0, %1, %2, %0" : "+r"(acc) : "r"(lumas), "r"(0));
    return acc;
#else
    return acc + (a & 255u) + (a >> 8 & 255u) + (b & 255u) + (b >> 8 & 255u);
#endif
}

/* Adds the sampled luma of one row to the sums of its `full` whole cells,
 * each 1 << shift pixels (shift 3..5): every other word from the cell's
 * first. */
static inline __attribute__((always_inline)) void row_cells(const unsigned int *row, unsigned int full,
                                                            unsigned int *sums, const unsigned int shift)
{
    const unsigned int words = 1u << (shift - 1);
    unsigned int cx;
    for (cx = 0; cx < full; ++cx, row += words) {
        /* 192 bytes ahead: the memory latency, not the sums, sets this loop's
         * time on the camera. */
        __builtin_prefetch(row + 48);
        if (words > 8)
            __builtin_prefetch(row + 56);
        /* Unrolled by hand (4, 8 or 16 words a cell). */
        unsigned int sum = luma_pairs(0, row[0], row[2]);
        if (words > 4)
            sum = luma_pairs(sum, row[4], row[6]);
        if (words > 8) {
            sum = luma_pairs(sum, row[8], row[10]);
            sum = luma_pairs(sum, row[12], row[14]);
        }
        sums[cx] += sum;
    }
}

/* row_cells for a tone tap row of 32-pixel cells: a cell's words 2 and 6 are also tone cell cx's taps and its
 * words 10 and 14 tone cell cx + 1's. Their Cb join cb and their Cr join cr, a sum in each half (means_32.S on
 * ARM). */
#ifdef __arm__
void x70_clarity_row_cells_taps(const unsigned int *row, unsigned int full, unsigned int *sums, unsigned int *cb,
                                unsigned int *cr);
#else
static void x70_clarity_row_cells_taps(const unsigned int *row, unsigned int full, unsigned int *sums,
                                       unsigned int *cb, unsigned int *cr)
{
    unsigned int cx, k;
    for (cx = 0; cx < full; ++cx, row += 16) {
        unsigned int sum = 0;
        for (k = 0; k < 16; k += 4)
            sum = luma_pairs(sum, row[k], row[k + 2]);
        sums[cx] += sum;
        cb[cx] += (row[2] >> 16 & 255u) << 16 | (row[6] >> 16 & 255u);
        cr[cx] += (row[2] >> 24) << 16 | row[6] >> 24;
        cb[cx + 1] += (row[10] >> 16 & 255u) << 16 | (row[14] >> 16 & 255u);
        cr[cx + 1] += (row[10] >> 24) << 16 | row[14] >> 24;
    }
}
#endif

/* max(R, G, B) - Y at a chroma: BT.601 in Q8 at the centers of Cb and Cr's 4-code steps, in half codes. */
static unsigned int chroma_term(unsigned int cb, unsigned int cr)
{
    int b = 8 * (int)(cb >> 2) + 3 - 256, r = 8 * (int)(cr >> 2) + 3 - 256;
    int m = 359 * r, g = -183 * r - 88 * b, k = 454 * b;
    if (g > m)
        m = g;
    if (k > m)
        m = k;
    return (unsigned int)((m + 256) >> 9);
}

/* The packed word at tap (i, j) of tone cell (tr, tc) (include/x70_clarity.h). */
static unsigned int tone_tap(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                             unsigned int shift, unsigned int tr, unsigned int tc, unsigned int j, unsigned int i)
{
    unsigned int cell = 1u << shift, q = cell >> 2, y = (tr << shift) + (((2 * j + 1) * cell) >> 3);
    int pair = (int)(tc * 2 * q) - (int)q + (int)(((2 * i + 1) * 2 * q) >> 3);
    const unsigned int *row = (const unsigned int *)(data + (y < height ? y : height - 1) * stride);
    return row[pair < 0 ? 0 : (unsigned int)pair < width / 2 ? (unsigned int)pair : width / 2 - 1];
}

/* The tone cells' columns: the last pair's, plus one. */
static unsigned int tone_columns(unsigned int width, unsigned int shift)
{
    unsigned int q = (1u << shift) >> 2;
    return (width / 2 - 1 + q) / (2 * q) + 1;
}

void x70_clarity_tone_count(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                            unsigned int shift, unsigned int first, unsigned int end, unsigned short *terms)
{
    unsigned int columns = tone_columns(width, shift), tr, tc, i, j;
    for (tr = first; tr < end; ++tr)
        for (tc = 0; tc < columns; ++tc) {
            unsigned int cb = 0, cr = 0;
            for (j = 0; j < 4; ++j)
                for (i = 0; i < 4; ++i) {
                    unsigned int w = tone_tap(data, width, height, stride, shift, tr, tc, j, i);
                    cb += w >> 16 & 255u;
                    cr += w >> 24;
                }
            ++terms[chroma_term((cb + 8) >> 4, (cr + 8) >> 4)];
        }
}

int x70_clarity_geometry(unsigned int width, unsigned int height, struct x70_clarity_shot *shot)
{
    unsigned int shift;
    if (x70_clarity_shift(width, height, &shift))
        return -22;
    shot->width = width;
    shot->height = height;
    shot->shift = shift;
    shot->columns = (width + (1u << shift) - 1) >> shift;
    shot->rows = (height + (1u << shift) - 1) >> shift;
    shot->zoom = x70_clarity_picture_zoom(width, height, 4096u);
    return 0;
}

unsigned int x70_clarity_picture_zoom(unsigned int width, unsigned int height, unsigned int saved_scale_q12)
{
    unsigned long long span = height * 3u / 2u > width ? height * 3u / 2u : width;
    if (!saved_scale_q12 || saved_scale_q12 > 4096u)
        saved_scale_q12 = 4096u;
    return (unsigned int)((span * saved_scale_q12 + X70_CLARITY_FRAME_WIDTH / 2) / X70_CLARITY_FRAME_WIDTH);
}

void x70_clarity_means(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                       unsigned int shift, unsigned int first, unsigned int end, unsigned short *means,
                       unsigned int *sums, unsigned int *chroma, unsigned short *terms)
{
    unsigned int cell = 1u << shift, columns = (width + cell - 1) >> shift, full = width >> shift, cy, cx, y;
    unsigned int across = columns + 1, tones = tone_columns(width, shift), i, j, w;
    unsigned int *cb = chroma, *cr = chroma + across;
    /* The tone taps are sampled words only in 32-pixel cells: tap rows 4, 12, 20 and 28 of a cell row, a
     * cell's words 2, 6, 10 and 14. */
    if (shift != 5)
        x70_clarity_tone_count(data, width, height, stride, shift, first, end, terms);
    /* S: rounded Q8 mean of the sampled (even) rows of each cell. */
    for (cy = first; cy < end; ++cy) {
        unsigned int y0 = cy << shift, y1 = y0 + cell < height ? y0 + cell : height;
        unsigned int sampled = (y1 - y0 + 3) / 4;
        unsigned short *s = means + (cy - first) * columns;
        for (cx = 0; cx < columns; ++cx)
            sums[cx] = 0;
        if (shift == 5)
            for (cx = 0; cx < across; ++cx)
                cb[cx] = cr[cx] = 0;
        for (y = y0; y < y1; y += 4) {
            const unsigned int *row = (const unsigned int *)(data + y * stride);
            /* Whole cells first (from 8 pixels; a 4-pixel cell samples one word). */
            switch (shift) {
            case 3: row_cells(row, full, sums, 3); break;
            case 4: row_cells(row, full, sums, 4); break;
            case 5:
                if (((y - y0) & 7) == 4) {
                    x70_clarity_row_cells_taps(row, full, sums, cb, cr);
                    /* This row's taps outside the whole cells: before the first pair and from the last
                     * whole cell on. */
                    for (cx = 0; cx < tones; cx = cx ? cx + 1 : full ? full : 1)
                        for (i = 0; i < 4; ++i) {
                            int pair = (int)(16 * cx) - 6 + (int)(4 * i);
                            if (pair < 0 || (unsigned int)pair >= 16 * full) {
                                w = tone_tap(data, width, height, stride, 5, cy, cx, (y - y0) >> 3, i);
                                cb[cx] += w >> 16 & 255u;
                                cr[cx] += w >> 24;
                            }
                        }
                } else
                    row_cells(row, full, sums, 5);
                break;
            default: break;
            }
            for (cx = shift >= 3 ? full : 0; cx < columns; ++cx) {
                unsigned int first_word = cx << (shift - 1), last = first_word + (cell >> 1), sum = 0, k;
                if (last > width / 2)
                    last = width / 2;
                for (k = first_word; k + 2 < last; k += 4)
                    sum = luma_pair(luma_pair(sum, row[k]), row[k + 2]);
                if (k < last)
                    sum = luma_pair(sum, row[k]);
                sums[cx] += sum;
            }
        }
        for (cx = 0; cx < columns; ++cx) {
            unsigned int x0 = cx << shift, x1 = x0 + cell < width ? x0 + cell : width;
            unsigned int n = sampled * 2 * (((x1 - x0) / 2 + 1) / 2);   /* every other pixel pair */
            s[cx] = (unsigned short)((sums[cx] * 256u + n / 2) / n);
        }
        if (shift == 5) {
            /* Tap rows past the raster's last row read that row. */
            for (j = 0; j < 4; ++j)
                if (y0 + 8 * j + 4 >= height)
                    for (cx = 0; cx < tones; ++cx)
                        for (i = 0; i < 4; ++i) {
                            w = tone_tap(data, width, height, stride, 5, cy, cx, j, i);
                            cb[cx] += w >> 16 & 255u;
                            cr[cx] += w >> 24;
                        }
            for (cx = 0; cx < tones; ++cx)
                ++terms[chroma_term(((cb[cx] & 0xffffu) + (cb[cx] >> 16) + 8) >> 4,
                                    ((cr[cx] & 0xffffu) + (cr[cx] >> 16) + 8) >> 4)];
        }
    }
}

/* The luma code of pixel x. */
static inline unsigned int luma_at(const unsigned char *row, unsigned int x)
{
    return row[(x >> 1) * 4 + (x & 1)];
}

/* The edge map: `plane` holds the coarse level on entry and the map M (Q8) on return, cell by cell. A
 * sample is an edge where |Y - coarse| > 100 codes. */
static void edges(const unsigned char *data, unsigned int stride, const struct x70_clarity_shot *shot,
                  unsigned short *plane)
{
    unsigned int cell = 1u << shot->shift, cy, cx;
    for (cy = 0; cy < shot->rows; ++cy) {
        unsigned int y0 = cy << shot->shift, ny = shot->height - y0 < cell ? shot->height - y0 : cell;
        const unsigned char *a = data + (y0 + ny / 4) * stride, *b = data + (y0 + 3 * ny / 4) * stride;
        unsigned short *m = plane + cy * shot->columns;
        for (cx = 0; cx < shot->columns; ++cx) {
            unsigned int x0 = cx << shot->shift, nx = shot->width - x0 < cell ? shot->width - x0 : cell;
            unsigned int x1 = x0 + nx / 4, x2 = x0 + 3 * nx / 4, k = 0;
            int e = (int)m[cx];
            int d0 = (int)(luma_at(a, x1) << 8) - e, d1 = (int)(luma_at(a, x2) << 8) - e;
            int d2 = (int)(luma_at(b, x1) << 8) - e, d3 = (int)(luma_at(b, x2) << 8) - e;
            k += (d0 < 0 ? -d0 : d0) > EDGE_THRESHOLD << 8;
            k += (d1 < 0 ? -d1 : d1) > EDGE_THRESHOLD << 8;
            k += (d2 < 0 ? -d2 : d2) > EDGE_THRESHOLD << 8;
            k += (d3 < 0 ? -d3 : d3) > EDGE_THRESHOLD << 8;
            m[cx] = (unsigned short)((MAP_LOW << 8) + MAP_STEP * k);
        }
    }
}

void x70_clarity_base(const unsigned char *data, unsigned int stride, struct x70_clarity_shot *shot,
                      struct x70_clarity_scratch *scratch)
{
    unsigned int cells = shot->columns * shot->rows, i;
    unsigned short *s = shot->base, *p = scratch->plane;
    unsigned char *m = shot->gray[0];
    _Static_assert(sizeof shot->gray >= X70_CLARITY_MAX_CELLS, "the edge map fits the gray table");
    unsigned int zoom = shot->zoom;
    for (i = 0; i < cells; ++i)
        p[i] = s[i];
    blur(p, shot, X70_CLARITY_COARSE_VARIANCE, zoom);
    edges(data, stride, shot, p);
    blur(p, shot, X70_CLARITY_MAP_VARIANCE, zoom);
    for (i = 0; i < cells; ++i) {
        m[i] = (unsigned char)((p[i] + 128u) >> 8);
        p[i] = s[i];
    }
    blur(p, shot, X70_CLARITY_FLAT_VARIANCE, zoom);
    blur(s, shot, X70_CLARITY_EDGE_VARIANCE, zoom);
    /* B = FLAT + (EDGE - FLAT) (M - 128) / 128. */
    for (i = 0; i < cells; ++i)
        s[i] = (unsigned short)((int)p[i] + ((((int)s[i] - (int)p[i]) * (int)(m[i] - MAP_LOW) + 64) >> 7));
    /* The tone base: the commonest chroma term of the tone cells (the lowest such). */
    shot->tone_base = 0;
    for (i = 1; i < 256; ++i)
        if (scratch->terms[i] > scratch->terms[shot->tone_base])
            shot->tone_base = i;
}

int x70_clarity_analyze(const unsigned char *data, unsigned int width, unsigned int height,
                        unsigned int stride, struct x70_clarity_shot *shot,
                        struct x70_clarity_scratch *scratch)
{
    unsigned int i;
    if (((unsigned int)(unsigned long)data & 3) || (stride & 3) || stride < width * 2 ||
        x70_clarity_geometry(width, height, shot))
        return -22;
    for (i = 0; i < 256; ++i)
        scratch->terms[i] = 0;
    x70_clarity_means(data, width, height, stride, shot->shift, 0, shot->rows, shot->base, scratch->sums,
                      scratch->chroma, scratch->terms);
    x70_clarity_base(data, stride, shot, scratch);
    return 0;
}

static unsigned int clamp_cell(int c, unsigned int n)
{
    return c < 0 ? 0 : c >= (int)n ? n - 1 : (unsigned int)c;
}

/* n pixel pairs from words with the gray tone's weight: each Y becomes gray[B][Y], B
 * interpolated as acc (codes << q, the rounding added) and stepping by step a pair. */
static inline __attribute__((always_inline)) void gray_pass(unsigned int *words, unsigned int n, unsigned int acc,
                                                            int step, const unsigned char *gray, const unsigned int q)
{
    for (; n; --n, ++words, acc += (unsigned int)step) {
        unsigned int w = *words;
        const unsigned char *row = gray + ((acc >> q) << 8);
        *words = (w & 0xffff0000u) | row[w & 255u] | (unsigned int)row[w >> 8 & 255u] << 8;
    }
}

/* gray_pass for a segment whose B is one code: row is gray[B]. */
static inline __attribute__((always_inline)) void gray_flat(unsigned int *words, unsigned int n, const unsigned char *row)
{
    for (; n; --n, ++words) {
        unsigned int w = *words;
        *words = (w & 0xffff0000u) | row[w & 255u] | (unsigned int)row[w >> 8 & 255u] << 8;
    }
}

/* One segment of n pairs, B running from acc by step a pair, with the gray tone's weight. */
static inline __attribute__((always_inline)) void segment(unsigned int *words, unsigned int n, unsigned int acc,
                                                          int step, const struct x70_clarity_shot *shot,
                                                          const unsigned int q)
{
    if (!((acc ^ (acc + (n - 1) * (unsigned int)step)) >> q))
        gray_flat(words, n, shot->gray[acc >> q]);
    else
        gray_pass(words, n, acc, step, shot->gray[0], q);
}

#ifdef __arm__
/* Every whole segment of a row of 32-pixel cells, 16 pairs each, from words up to end (segment_32.S): base is
 * the upper cell row's B at the first segment's left cell, the lower cell row's `below` bytes on, and wy the
 * lower row's weight of 64. */
void x70_clarity_row_32(unsigned int *words, unsigned int *end, const unsigned short *base, int below, int wy,
                        const struct x70_clarity_shot *shot);
/* The same for 16- and 8-pixel cells (8 and 4 pairs a segment): M and S stills and small previews. */
void x70_clarity_row_16(unsigned int *words, unsigned int *end, const unsigned short *base, int below, int wy,
                        const struct x70_clarity_shot *shot);
void x70_clarity_row_8(unsigned int *words, unsigned int *end, const unsigned short *base, int below, int wy,
                       const struct x70_clarity_shot *shot);
_Static_assert(__builtin_offsetof(struct x70_clarity_shot, quiet) == 24 &&
               __builtin_offsetof(struct x70_clarity_shot, gray) == 26140, "segment_32.S's offsets");
#endif

/* Pair k of a row sits at half-pixel coordinate 4k + 2 - cell; with k' = k - cell / 4 and m = cell / 2 pairs
 * per cell it lies in segment floor(k' / m), between the centers of cells sx and sx + 1, at weight
 * 4 (k' mod m) + 2 of 4m toward sx + 1. Rows are the same in y. */
static inline __attribute__((always_inline)) void row_body(const struct x70_clarity_shot *shot, unsigned char *row,
                                                           unsigned int y, const unsigned int shift)
{
    const unsigned int cell = 1u << shift, m = cell >> 1, q = 2 * shift + 10;
    const int span = (int)(cell * 2);
    unsigned int count = shot->width / 2, columns = shot->columns, k, n, sx;
    int u = (int)(2 * y + 1) - (int)cell, s = u >> (shift + 1), wy = u - (s << (shift + 1));
    const unsigned short *b0 = shot->base + clamp_cell(s, shot->rows) * columns;
    const unsigned short *b1 = shot->base + clamp_cell(s + 1, shot->rows) * columns;
    unsigned int *words = (unsigned int *)row;
    /* B at cell column c blended vertically, scaled by span: B0 (span - wy) + B1 wy. */
    int l0 = b0[0] * (span - wy) + b1[0] * wy, l1;
    const unsigned int half = 1u << (q - 1);
    /* The partial segment before the first cell center. */
    n = cell >> 2 < count ? cell >> 2 : count;
    segment(words, n, (unsigned int)(l0 * span) + half, 0, shot, q);
    k = n;
    sx = 0;
#ifdef __arm__
    /* Whole segments of 32-, 16- or 8-pixel cells, up to the last cell center. */
    if (shift >= 3 && shift <= 5 && count > k) {
        unsigned int segments = (count - k) / m;
        if (segments > columns - 1)
            segments = columns - 1;
        if (segments) {
            void (*const kernel)(unsigned int *, unsigned int *, const unsigned short *, int, int,
                                 const struct x70_clarity_shot *) =
                shift == 5 ? x70_clarity_row_32 : shift == 4 ? x70_clarity_row_16 : x70_clarity_row_8;
            kernel(words + k, words + k + m * segments, b0, (int)((const char *)b1 - (const char *)b0), wy, shot);
            k += m * segments;
            sx = segments;
            l0 = b0[sx] * (span - wy) + b1[sx] * wy;
        }
    }
#endif
    /* Segments between two cell centers, the last clamped. */
    for (; k < count; ++sx, k += n) {
        unsigned int c = sx + 1 < columns ? sx + 1 : columns - 1;
        l1 = b0[c] * (span - wy) + b1[c] * wy;
        n = m < count - k ? m : count - k;
        segment(words + k, n, (unsigned int)(l0 * span + 2 * (l1 - l0)) + half, 4 * (l1 - l0), shot, q);
        l0 = l1;
    }
}

/* One body per cell size, so that the cell geometry is constant in the loops. */
static void row_pass(const struct x70_clarity_shot *shot, unsigned char *row, unsigned int y)
{
    switch (shot->shift) {
    case 2: row_body(shot, row, y, 2); break;
    case 3: row_body(shot, row, y, 3); break;
    case 4: row_body(shot, row, y, 4); break;
#ifdef X70_CLARITY_SHIFT_6
    /* XPP bodies whose plane takes 64-pixel cells (lib/clarity/xpp/clarity_regs.c: 6000 x 4000 at
     * 94 x 63 cells). Without it the default case lays 64-pixel cells out as 32-pixel ones. */
    case 6: row_body(shot, row, y, 6); break;
#endif
    default: row_body(shot, row, y, 5); break;
    }
}

void x70_clarity_rows(const struct x70_clarity_shot *shot, unsigned char *rows, unsigned int count,
                      unsigned int stride, unsigned int first_row)
{
    unsigned int r;
    for (r = 0; r < count; ++r)
        row_pass(shot, rows + r * stride, first_row + r);
}
