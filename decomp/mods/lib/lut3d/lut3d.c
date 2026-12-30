#include "lut3d.h"
#include "lut3d_dense.h"

#ifdef __ARM_FEATURE_SIMD32
#include <arm_acle.h>
#endif
#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
#include <arm_neon.h>
#endif

#define PREPARED_AXIS 0, 16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 176, 192, 208, 224, 240, 255
const unsigned char FM_Lut3dPreparedKnots[3 * LUT3D_RGB_MAX] = {PREPARED_AXIS, PREPARED_AXIS, PREPARED_AXIS};
#undef PREPARED_AXIS

/* Lower node and Q8 fraction of byte v on a grid of size nodes (the top byte
 * takes cell size-2 at fraction 256). */
static unsigned int cell(unsigned int v, unsigned int size, unsigned int *fraction)
{
    unsigned int position = v * (size - 1), lower = position / 255;
    if (lower == size - 1) lower--;
    *fraction = ((position - lower * 255) * 256u + 127) / 255;
    return lower;
}

int lut3d_rgb_init(struct lut3d_rgb *lut, const unsigned int *nodes, unsigned int size,
                   const unsigned char *knots, unsigned int sad4, unsigned int sad8)
{
    unsigned int a, v, f, i, stride;
    if (!lut || !nodes || size < 2 || size > LUT3D_RGB_MAX) return -22;
    if (knots)
        for (a = 0; a < 3; a++) {
            const unsigned char *k = knots + a * size;
            if (k[0] != 0 || k[size - 1] != 255) return -22;
            for (i = 1; i < size; i++)
                if (k[i] <= k[i - 1]) return -22;
        }
    for (a = 0, stride = 1; a < 3; a++, stride *= size)
        for (v = 0, i = 0; v < 256; v++) {
            unsigned int lower;
            if (knots) {
                const unsigned char *k = knots + a * size;
                while (i < size - 2 && v >= k[i + 1]) i++;
                lower = i;
                f = ((v - k[i]) * 256u + (k[i + 1] - k[i]) / 2) / (k[i + 1] - k[i]);
            } else {
                lower = cell(v, size, &f);
            }
            lut->axis[a][v] = f << 23 | stride << 13 | lower * stride;
        }
    lut->nodes = nodes;
    lut->sad4 = sad4;
    lut->sad8 = sad8;
    return 0;
}

/* Byte value of node i on an axis: its knot, or the even spacing rounded. */
static unsigned int position(unsigned int i, unsigned int size, const unsigned char *knots)
{
    return knots ? knots[i] : (i * 255u + (size - 1) / 2) / (size - 1);
}

/* A chroma field (d + 128) * 8 of a node whose color has chroma p about neutral (1/8192 code), for the output's
 * chroma times level / 128: (p + d) * level - p * 128, in 1/(128 * 8192) code, back to an eighth. */
static unsigned int with_level(unsigned int field, int p, unsigned int level)
{
    int c = p + ((int)field - 1024) * 1024, x = c * (int)level - p * 128;
    int f = 1024 + ((x + (1 << 16)) >> 17);
    return (unsigned int)(f < 0 ? 0 : f > 2040 ? 2040 : f);
}

void lut3d_rgb_with_color(unsigned int *out, const unsigned int *nodes, unsigned int size,
                          const unsigned char *knots, unsigned int level)
{
    unsigned int r, g, b;
    for (b = 0; b < size; b++)
        for (g = 0; g < size; g++)
            for (r = 0; r < size; r++) {
                unsigned int i = r + size * (g + size * b), n = nodes[i];
                int R = (int)position(r, size, knots), G = (int)position(g, size, knots ? knots + size : 0);
                int B = (int)position(b, size, knots ? knots + 2 * size : 0);
                out[i] = with_level(n & 0x7ffu, -1382 * R - 2714 * G + 4096 * B, level) | (n & 0x1ff800u) |
                         with_level(n >> 21, 4096 * R - 3430 * G - 666 * B, level) << 21;
            }
}

static unsigned int span_edge(unsigned int left, unsigned int right)
{
#ifdef __ARM_FEATURE_SIMD32
    return __usad8(left, right);
#else
    unsigned int distance = 0;
    for (unsigned int shift = 0; shift < 32; shift += 8) {
        unsigned int a = (left >> shift) & 255, b = (right >> shift) & 255;
        distance += a > b ? a - b : b - a;
    }
    return distance;
#endif
}

#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
static inline void feather_pairs(unsigned int *p, const unsigned int *edges)
{
    unsigned char *pixels = (unsigned char *)(p - 2);
    uint8x16_t output = vld1q_u8(pixels);
    uint8x8_t boundary = vget_low_u8(vextq_u8(output, output, 4));
    uint8x8_t input = vld1_u8((const unsigned char *)edges);
    int16x8_t residual = vreinterpretq_s16_u16(vsubl_u8(boundary, input));
    int16x4_t change = vsub_s16(vget_high_s16(residual), vget_low_s16(residual));
    int16x4_t outer = vrshr_n_s16(change, 3);
    int16x4_t inner = vrshr_n_s16(vmla_n_s16(change, change, 2), 3);
    /* A gated input lane differs by at most 32 and an output lane by at
     * most 255. The rounded 3/8 adjustment remains in signed byte range. */
    int8x8_t left_adjustment = vmovn_s16(vcombine_s16(outer, inner));
    int8x8_t right_adjustment = vreinterpret_s8_s32(vrev64_s32(vreinterpret_s32_s8(left_adjustment)));
    uint8x16_t bias = vdupq_n_u8(128);
    int8x16_t signed_output = vreinterpretq_s8_u8(veorq_u8(output, bias));
    int8x8_t left = vqadd_s8(vget_low_s8(signed_output), left_adjustment);
    int8x8_t right = vqsub_s8(vget_high_s8(signed_output), right_adjustment);
    vst1q_u8(pixels, veorq_u8(vreinterpretq_u8_s8(vcombine_s8(left, right)), bias));
}
#else
static void add_lane(unsigned int *word, unsigned int shift, int amount)
{
    int value = (int)((*word >> shift) & 255) + amount;
    unsigned int clamped = value < 0 ? 0 : value > 255 ? 255 : (unsigned int)value;
    *word = (*word & ~(255u << shift)) | (clamped << shift);
}
#endif

void FM_Lut3dSmoothSpans(unsigned int *words, const unsigned int *edges, unsigned int count)
{
    /* A 32-code four-lane difference prevents blending across an abrupt
     * input edge. Only the added correction is blended, never input pixels. */
    for (unsigned int boundary = 8; boundary + 1 < count; boundary += 8, edges += 2) {
        if (span_edge(edges[0], edges[1]) > 32)
            continue;
        unsigned int *p = words + boundary;
#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
        feather_pairs(p, edges);
#else
        for (unsigned int shift = 0; shift < 32; shift += 8) {
            int left = (int)((p[-1] >> shift) & 255) - (int)((edges[0] >> shift) & 255);
            int right = (int)((p[0] >> shift) & 255) - (int)((edges[1] >> shift) & 255);
            int first = (right - left + 4) >> 3;
            int second = (3 * (right - left) + 4) >> 3;
            add_lane(p - 2, shift, first);
            add_lane(p - 1, shift, second);
            add_lane(p, shift, -second);
            add_lane(p + 1, shift, -first);
        }
#endif
    }
}

/* The generic delta kernel: lut3d_delta.S's lookup and span walk in C, for the widths that keep no ARMv7 fast path.
 * The 8-, 4- and 1-word spans differ only in their mean and their rounding term, so one lookup and one apply serve
 * all three; the C picks the path rather than a second kernel per width. */
#if !defined(__arm__)
/* Byte-wise saturating add and subtract of four 8-bit lanes (ARM's UQADD8 and UQSUB8). */
/* The byte mean of n words (n = 8, 4 or 2), the kernel's UHADD8 trees: per-lane halving adds, never a divide,
 * so an odd sum drops its low bit at each step (the mean is the tree's, not the sum's). */
static unsigned int mean2(unsigned int a, unsigned int b)
{
    unsigned int out = 0, lane;
    for (lane = 0; lane < 32; lane += 8)
        out |= (((a >> lane) & 0xffu) + ((b >> lane) & 0xffu)) >> 1 << lane;
    return out;
}

static unsigned int mean4(const unsigned int *q)
{
    return mean2(mean2(q[0], q[1]), mean2(q[2], q[3]));
}

static unsigned int mean_of(const unsigned int *w, unsigned int n)
{
    return n == 8 ? mean2(mean4(w), mean4(w + 4)) : n == 4 ? mean4(w) : mean2(w[0], w[1]);
}

static unsigned int difference(unsigned int a, unsigned int b)
{
    unsigned int sum = 0, lane;
    for (lane = 0; lane < 32; lane += 8) {
        unsigned int x = (a >> lane) & 0xffu, y = (b >> lane) & 0xffu;
        sum += x > y ? x - y : y - x;
    }
    return sum;
}

/* Whether the n words share a lookup: four of them (0, 2, 5 and 7 of 8) differ from the mean by at most limit, and the
 * chroma of the first and the last by at most an eighth of it. */
static int shares(const unsigned int *w, unsigned int mean, unsigned int n, unsigned int limit, int ends)
{
    if (!ends) {
        /* The live walk's rule (lut3d_rgb_delta_live): the sum over all n words. */
        unsigned int all = 0;
        for (unsigned int i = 0; i < n; i++) all += difference(w[i], mean);
        return all <= limit;
    }
    unsigned int sum = n == 8 ? difference(w[0], mean) + difference(w[2], mean) + difference(w[5], mean) +
                                    difference(w[7], mean)
                              : difference(w[0], mean) + difference(w[1], mean) + difference(w[2], mean) +
                                    difference(w[3], mean);
    return sum <= limit && 2 * difference(w[0] >> 16, w[n - 1] >> 16) <= limit >> 2;
}


/* One lookup (lut3d.h and lut3d_delta.S's LOOKUP_RGB) at the span's mean word m, for one lane: the value the lane
 * takes, 128 + its change. span is the number of words the mean stands for (8, 4 or 2), whose rounding term the
 * kernel keeps per span size; round is the kernel's fourth argument, one level for luma and one for chroma. */
static unsigned int lookup_sum(const struct lut3d_rgb *lut, unsigned int m, unsigned int span,
                               unsigned int lane)
{
    static const int kr[3] = {653, 500, 192}, kb[3] = {724, 547, 192}, kg[3] = {75, 72, 64};
    unsigned int which = span == 8 ? 0 : span == 4 ? 1 : 2;
    int mean = (int)((m & 0xffu) + ((m >> 8) & 0xffu)) >> 1;
    int cb = (int)((m >> 16) & 0xffu) - 128, cr = (int)(m >> 24) - 128;
    long rv = mean + ((359 * cr + kr[which]) >> 8);
    long bv = mean + ((454 * cb + kb[which]) >> 8);
    long gv = mean - ((183 * cr + 88 * cb + kg[which]) >> 8);
    unsigned int e[3], t, offset, weight[4], node[4];
    unsigned int sum = 0;
    int i, j;
    rv = rv < 0 ? 0 : rv > 255 ? 255 : rv;
    bv = bv < 0 ? 0 : bv > 255 ? 255 : bv;
    gv = gv < 0 ? 0 : gv > 255 ? 255 : gv;
    e[0] = lut->axis[0][rv];
    e[1] = lut->axis[1][gv];
    e[2] = lut->axis[2][bv];
    offset = (e[0] + e[1] + e[2]) & 0x1fffu;
    /* Descending by fraction (the entries' top bits), as the kernel's compare-and-swap runs sort them. */
    for (i = 0; i < 3; i++)
        for (j = i + 1; j < 3; j++)
            if (e[j] > e[i]) { t = e[i]; e[i] = e[j]; e[j] = t; }
    node[0] = lut->nodes[offset];
    node[1] = lut->nodes[offset + ((e[0] >> 13) & 0x3ffu)];
    node[2] = lut->nodes[offset + ((e[0] >> 13) & 0x3ffu) + ((e[1] >> 13) & 0x3ffu)];
    node[3] = lut->nodes[offset + ((e[0] >> 13) & 0x3ffu) + ((e[1] >> 13) & 0x3ffu) + ((e[2] >> 13) & 0x3ffu)];
    weight[0] = 32 - (e[0] >> 26);
    weight[1] = (e[0] >> 26) - (e[1] >> 26);
    weight[2] = (e[1] >> 26) - (e[2] >> 26);
    weight[3] = e[2] >> 26;
    for (i = 0; i < 4; i++)
        sum += weight[i] * (lane == 0 ? (node[i] >> 11) & 0x3ffu
                             : lane == 1 ? node[i] & 0x7ffu : node[i] >> 21);
    return sum;
}

static unsigned int lookup_lane(const struct lut3d_rgb *lut, unsigned int m, unsigned int round,
                                unsigned int span, unsigned int lane)
{
    unsigned int sum = lookup_sum(lut, m, span, lane);
    unsigned int bias = round & 0xffu;
    /* Luma's level is halved back (the kernel's own lane); chroma's is added whole. */
    /* Cb shares its 16 bits with the luma sum in the kernel's register, so a carry out of it is dropped. */
    return lane == 0 ? (unsigned int)((sum + bias - (bias >> 1)) >> 7) & 0xffu
         : lane == 1 ? (unsigned int)(((sum + bias) & 0xffffu) >> 8)
                     : (unsigned int)((sum + bias) >> 8) & 0xffu;
}

static unsigned long long lut3d_rgb_fraction(const struct lut3d_rgb *lut, unsigned int word)
{
    unsigned int y = lookup_sum(lut, word, 2, 0) << 1;
    unsigned int cb = lookup_sum(lut, word, 2, 1);
    unsigned int cr = lookup_sum(lut, word, 2, 2);
    unsigned int low = (y >> 8) * 0x0101u | (cb >> 8) << 16 | (cr >> 8) << 24;
    unsigned int fraction = (y & 255u) * 0x0101u | (cb & 255u) << 16 | (cr & 255u) << 24;
    return (unsigned long long)fraction << 32 | low;
}

unsigned int FM_Lut3dSampleWord(const struct lut3d_rgb *lut, unsigned int word)
{
    unsigned int y = lookup_lane(lut, word, LUT3D_ROUND_NEAREST, 2, 0) ^ 128u;
    unsigned int cb = lookup_lane(lut, word, LUT3D_ROUND_NEAREST, 2, 1) ^ 128u;
    unsigned int cr = lookup_lane(lut, word, LUT3D_ROUND_NEAREST, 2, 2) ^ 128u;
    return y | y << 8 | cb << 16 | cr << 24;
}


/* Add the lookup's change to n words in place: each lane plus its value less 128, saturated, which is the kernel's
 * UQADD8 of the positive part then UQSUB8 of the negative. */
static void apply_change(unsigned int *w, unsigned int count, const unsigned int change[3])
{
    unsigned int i, lane;
    for (i = 0; i < count; i++) {
        unsigned int out = 0;
        for (lane = 0; lane < 32; lane += 8) {
            /* The plane's lanes are Y0, Y1, Cb, Cr: the lookup's luma serves both Y lanes. */
            static const unsigned int which[4] = {0, 0, 1, 2};
            int v = (int)((w[i] >> lane) & 0xffu) + (int)change[which[lane / 8]] - 128;
            out |= (unsigned int)(v < 0 ? 0 : v > 255 ? 255 : v) << lane;
        }
        w[i] = out;
    }
}


static void delta_walk(const struct lut3d_rgb *lut, unsigned int *words, const unsigned int *end, unsigned int round,
                       int ends)
{
    unsigned int change[3], lane;
    unsigned int *p = words;
    while (p < end) {
        unsigned int mean = mean_of(p, 8);
        if (shares(p, mean, 8, lut->sad8, ends)) {
            for (lane = 0; lane < 3; lane++) change[lane] = lookup_lane(lut, mean, round, 8, lane);
            apply_change(p, 8, change);
            p += 8;
            continue;
        }
        /* Not shared by 8: per 4 words, and else per word. */
        for (unsigned int q = 0; q < 8; q += 4) {
            unsigned int *four = p + q;
            mean = mean_of(four, 4);
            if (shares(four, mean, 4, lut->sad4, ends)) {
                for (lane = 0; lane < 3; lane++) change[lane] = lookup_lane(lut, mean, round, 4, lane);
                apply_change(four, 4, change);
                continue;
            }
            for (unsigned int k = 0; k < 4; k++) {
                for (lane = 0; lane < 3; lane++) change[lane] = lookup_lane(lut, four[k], round, 2, lane);
                apply_change(four + k, 1, change);
            }
        }
        p += 8;
    }
}

void lut3d_rgb_delta(const struct lut3d_rgb *lut, unsigned int *words, const unsigned int *end, unsigned int round)
{
    delta_walk(lut, words, end, round, 1);
}

void lut3d_rgb_delta_live(const struct lut3d_rgb *lut, unsigned int *words, const unsigned int *end,
                          unsigned int round)
{
    delta_walk(lut, words, end, round, 0);
}

void lut3d_rgb_exact(const struct lut3d_rgb *lut, unsigned int *words, const unsigned int *end, unsigned int round)
{
    for (unsigned int *word = words; word < end; ++word) {
        unsigned int change[3];
        for (unsigned int lane = 0; lane < 3; ++lane)
            change[lane] = lookup_lane(lut, *word, round, 2, lane);
        apply_change(word, 1, change);
    }
}
#endif

#if defined(__arm__)
/* The ARM lookup blends all three lanes in one pass. */
unsigned long long lut3d_rgb_fraction(const struct lut3d_rgb *, unsigned int word);
#endif

/* Ranks of a toroidally tiled void-and-cluster pattern. A threshold of f
 * selects f of the 256 positions. Use different phases for luma and chroma
 * so a constant fractional correction does not introduce a hue bias. */
static const unsigned char still_dither_rank[16][16] = {
#include "still_dither_rank.inc"
};

static int smooth_span(const unsigned int *begin, const unsigned int *end)
{
    for (const unsigned int *p = begin + 1; p < end; ++p)
        if (span_edge(*begin, *p) > 8u) return 0;
    return 1;
}

static unsigned int dither_word(unsigned int word, unsigned int low, unsigned int fraction,
                               unsigned int rank)
{
#ifdef __ARM_FEATURE_SIMD32
    unsigned int round_up;
    __asm__("usub8 %0, %1, %2\n\tsel %0, %3, %4"
            : "=&r"(round_up) : "r"(rank), "r"(fraction), "r"(0), "r"(0x01010101u) : "cc");
    unsigned int change = __uadd8(low, round_up);
    return __uqsub8(__uqadd8(word, __uqsub8(change, 0x80808080u)),
                    __uqsub8(0x80808080u, change));
#else
    unsigned int output = 0;
    for (unsigned int lane = 0; lane < 4; ++lane) {
        int value = (int)(word & 255u) + (int)(low & 255u) - 128
                    + ((fraction & 255u) > (rank & 255u));
        unsigned int clipped = value < 0 ? 0u : (value > 255 ? 255u : (unsigned int)value);
        output |= clipped << (8u * lane);
        word >>= 8;
        low >>= 8;
        fraction >>= 8;
        rank >>= 8;
    }
    return output;
#endif
}

static void dither_span(const struct lut3d_rgb *lut, unsigned int *begin, unsigned int *end,
                        unsigned int pair, unsigned int row)
{
    /* Two rows and two samples per rank keep some of the pattern's energy
     * through JPEG quantization. One luma sample here is one pixel pair. */
    row >>= 1;
    const unsigned char *y = still_dither_rank[row & 15u];
    const unsigned char *cb = still_dither_rank[(row + 5u) & 15u];
    const unsigned char *cr = still_dither_rank[(row + 11u) & 15u];
    unsigned int previous = *begin;
    unsigned long long correction = lut3d_rgb_fraction(lut, previous);
    for (unsigned int *p = begin; p < end; ++p, ++pair) {
        unsigned int word = *p;
        if (word != previous) {
            previous = word;
            correction = lut3d_rgb_fraction(lut, word);
        }
        unsigned int rank = y[pair & 15u] * 0x0101u | (unsigned int)cb[(pair >> 1) & 15u] << 16 |
                            (unsigned int)cr[((pair >> 1) + 7u) & 15u] << 24;
        *p = dither_word(word, (unsigned int)correction, (unsigned int)(correction >> 32), rank);
    }
}

static void nearest_run(const struct lut3d_rgb *lut, unsigned int *begin, unsigned int *end,
                        int exact)
{
    if (!exact && end - begin >= 8) {
        unsigned int *shared_end = begin + ((end - begin) & ~7);
        lut3d_rgb_delta(lut, begin, shared_end, LUT3D_ROUND_NEAREST);
        begin = shared_end;
    }
    if (begin < end) lut3d_rgb_exact(lut, begin, end, LUT3D_ROUND_NEAREST);
}

void lut3d_rgb_still_dither(const struct lut3d_rgb *lut, unsigned int *begin, unsigned int *end,
                            unsigned int pair, unsigned int row, int exact)
{
    unsigned int *run = begin;
    int was_smooth = 0;
    for (unsigned int *at = begin; at < end;) {
        unsigned int *next = end - at < 8 ? end : at + 8;
        int smooth = smooth_span(at, next);
        if (smooth != was_smooth) {
            if (was_smooth)
                dither_span(lut, run, at, pair + (unsigned int)(run - begin), row);
            else
                nearest_run(lut, run, at, exact);
            run = at;
            was_smooth = smooth;
        }
        at = next;
    }
    if (was_smooth)
        dither_span(lut, run, end, pair + (unsigned int)(run - begin), row);
    else
        nearest_run(lut, run, end, exact);
}

static inline int scale_delta(int delta, int percent)
{
    int scaled = delta * percent;
    return (scaled + (scaled >= 0 ? 50 : -50)) / 100;
}

void lut3d_rgb_scale_opacity(unsigned int *out, const unsigned int *nodes,
                             unsigned int count, unsigned int percent)
{
    if (percent >= 100u) {
        if (out != nodes)
            for (unsigned int i = 0; i < count; ++i) out[i] = nodes[i];
        return;
    }
    if (percent == 0u) {
        const unsigned int identity = LUT3D_RGB_NODE(512u, 1024u, 1024u);
        for (unsigned int i = 0; i < count; ++i) out[i] = identity;
        return;
    }
    const int p = (int)percent;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int n = nodes[i];
        int cb8 = scale_delta((int)(n & 0x7ffu) - 1024, p) + 1024;
        int y4 = scale_delta((int)((n >> 11) & 0x3ffu) - 512, p) + 512;
        int cr8 = scale_delta((int)((n >> 21) & 0x7ffu) - 1024, p) + 1024;
        out[i] = LUT3D_RGB_NODE((unsigned int)y4, (unsigned int)cb8, (unsigned int)cr8);
    }
}

