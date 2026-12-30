/* The X100VI gain row as a luma lookup (film_toe.h). No firmware calls. */
#include "film_toe.h"

static const unsigned char body_widths[7] = {6, 6, 7, 8, 9, 10, 11};                      /* log2: 64 ... 2048 */
static const unsigned char row_widths[13] = {2, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9, 10, 10};   /* 4 ... 1024 */

/* The engine's piecewise cubic Bezier at x (emulator/film_stage.py bezier: t in 9 bits, rounded): segment k spans
 * 1 << (widths[k] + bias) inputs and runs through points 3k..3k+3; past the last segment, the last point. */
static unsigned int bezier(const unsigned short *p, const unsigned char *widths, unsigned int segments,
                           unsigned int bias, unsigned int x)
{
    unsigned int k, start = 0, shift;
    for (k = 0; k != segments; ++k) {
        shift = bias + (widths[k] & 15);
        if (x < start + (1u << shift)) {
            unsigned long long t = (unsigned long long)(x - start) << 9 >> shift, u = 512 - t;
            return (unsigned int)((u*u*u*p[3*k] + 3*u*u*t*p[3*k + 1] + 3*u*t*t*p[3*k + 2] + t*t*t*p[3*k + 3]
                                   + (1ull << 26)) >> 27);
        }
        start += 1u << shift;
    }
    return p[3*segments];
}

static unsigned int curve(const unsigned char *segments, const unsigned short *points, unsigned int x)
{
    unsigned char widths[FILM_TOE_CURVE_SEGMENTS];
    unsigned int k;
    for (k = 0; k != FILM_TOE_CURVE_SEGMENTS; ++k)
        widths[k] = segments[k] & 7;
    return bezier(points, widths, FILM_TOE_CURVE_SEGMENTS, 4, x);
}

void film_toe_row(unsigned short out[FILM_TOE_CONTROLS], const unsigned short anchors[4][FILM_TOE_CONTROLS],
                  int h, int s, unsigned int split)
{
    unsigned int i, low, n;
    int t;
    for (i = 0; i != FILM_TOE_CONTROLS; ++i) {
        t = i < split ? s : h;
        t = t < -4 ? 0 : t > 8 ? 12 : t + 4;        /* half steps above the -2 anchor */
        low = t >= 8 ? 2u : (unsigned int)t / 4u;
        n = (unsigned int)t - 4u*low;
        out[i] = (unsigned short)((anchors[low][i]*(4u - n) + anchors[low + 1][i]*n + 2u) >> 2);
    }
}

/* The stage's 8-bit luma of a gray whose curve output is u14 (emulator/film_stage.py ycbcr). */
static unsigned int gray_luma(unsigned int u14)
{
    unsigned int r = u14 >> 6;
    return (((306u*r) >> 7) + ((601u*r) >> 7) + ((117u*r) >> 7) + 4u) >> 3;
}

int film_toe_lookup(const struct film_toe_stage *stage, struct film_toe_table *table, unsigned int work[256])
{
    unsigned int b, y, first = 256, last = 0, changed = 0, floor = 0;
    unsigned char *luma = table->luma;
    unsigned short *chroma = table->chroma;
    int *sum = (int *)work;
    for (y = 0; y != 256; ++y)
        sum[y] = chroma[y] = 0;
    /* Every brightness: the stage's curve output and luma, and the X100VI's curve output for it (u14); their
     * difference summed per stage luma. */
    for (b = 0; b != 4096; ++b) {
        unsigned int x = b*bezier(stage->gain, body_widths, 7, 0, b) >> 9;
        unsigned int e = b*bezier(stage->row, row_widths, 13, 0, b) >> 5;      /* 12.4 */
        unsigned int at, part, low, high, own;
        if (x > 4095) x = 4095;
        if (e > 4095*16) e = 4095*16;
        at = e >> 4, part = e & 15;
        low = curve(stage->film_segments, stage->film_points, at);
        high = part ? curve(stage->film_segments, stage->film_points, at + 1) : low;
        own = curve(stage->segments, stage->points, x);
        y = gray_luma(own);
        if (y > 255) y = 255;
        sum[y] += (int)((low*(16 - part) + high*part + 8) >> 4) - (int)own;
        chroma[y] += 1;
    }
    /* work[y]: the X100VI's u14 for a stage luma y, its center plus the mean difference. */
    for (y = 0; y != 256; ++y)
        if (chroma[y]) {
            int n = chroma[y], mean = (sum[y] >= 0 ? sum[y] + n/2 : sum[y] - n/2)/n, value = 64*(int)y + 32 + mean;
            work[y] = (unsigned int)(value < 0 ? 0 : value > 16383 ? 16383 : value);
            if (first == 256) first = y;
            last = y;
        }
    if (first == 256)
        first = last = 0, work[0] = 32, chroma[0] = 1;
    /* Lumas no brightness reaches: between two reached ones, the line through them; outside, their offset. */
    for (y = first; y-- != 0;)
        work[y] = work[first] > (first - y)*64 ? work[first] - (first - y)*64 : 0;
    for (y = last + 1; y < 256; ++y)
        work[y] = work[last] + (y - last)*64 < 16383 ? work[last] + (y - last)*64 : 16383;
    for (y = first; y < last;) {
        unsigned int next = y + 1, i;
        while (!chroma[next]) ++next;
        for (i = y + 1; i < next; ++i)
            work[i] = (work[y]*(next - i) + work[next]*(i - y) + (next - y)/2)/(next - y);
        y = next;
    }
    for (y = 0; y != 256; ++y) {
        unsigned int value = work[y] >> 6, center = 64*y + 32, factor;
        if (value < floor) value = floor;       /* never decreasing */
        floor = value;
        factor = y < 2 ? 256 : (work[y]*256 + center/2)/center;
        factor = factor < 128 ? 128 : factor > 512 ? 512 : factor;
        luma[y] = (unsigned char)(value > 255 ? 255 : value);
        chroma[y] = (unsigned short)factor;
        if (luma[y] != y || factor != 256) {
            if (!changed) table->first = (unsigned char)y;
            table->last = (unsigned char)y;
            changed = 1;
        }
    }
    if (!changed)
        table->first = 255, table->last = 0;
    return (int)changed;
}

_Static_assert(__builtin_offsetof(struct film_toe_table, chroma) == 256, "toe_pairs.S reads the table at this offset");

#if !defined(__arm__)
/* The pair loops; on the camera toe_pairs.S, the same bytes (tests/test_toe_pairs.py). */

/* v >> 8 saturated to 0..255. */
static inline unsigned int byte_of_q8(int v)
{
    v >>= 8;
    return v < 0 ? 0u : v > 255 ? 255u : (unsigned int)v;
}

void film_toe_pairs(unsigned int *words, const unsigned int *end, const struct film_toe_table *table)
{
    const unsigned int first = table->first, last = table->last;
    const unsigned char *luma = table->luma;
    const unsigned short *chroma = table->chroma;
    for (; words != end; ++words) {
        unsigned int w = *words, y0 = w & 255, y1 = w >> 8 & 255;
        int k, c;
        if ((y0 > last && y1 > last) || (y0 < first && y1 < first))
            continue;
        k = chroma[(y0 + y1) >> 1];
        /* 128 + ((c - 128) k + 128 >> 8), saturated, as (c k + 32896 - 128 k) >> 8. */
        c = 32896 - (k << 7);
        *words = luma[y0] | (unsigned int)luma[y1] << 8 | byte_of_q8((int)(w >> 16 & 255) * k + c) << 16 |
                 byte_of_q8((int)(w >> 24) * k + c) << 24;
    }
}

void film_toe_gray_pairs(unsigned int *words, const unsigned int *end, const struct film_toe_table *table)
{
    const unsigned char *luma = table->luma;
    for (; words != end; ++words) {
        unsigned int w = *words;
        if (w >> 16 != 0x8080u)
            film_toe_pairs(words, words + 1, table);
        else
            *words = luma[w & 255] | (unsigned int)luma[w >> 8 & 255] << 8 | 0x80800000u;
    }
}
#endif
