#include "lut3d.h"

#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
#include <arm_acle.h>
#include <arm_neon.h>

/* AArch32 NEON has no indexed vector loads. Keep gathers explicit so each
 * lane can address a different cell without changing the table layout. */
static inline __attribute__((always_inline))
uint32x4_t gather(const unsigned int *table, uint32x4_t index)
{
    uint32x4_t result;
    unsigned int first, second;
    /* ARM can fold the index scale into each load. Return a pair of
     * cells to NEON together so the lanes never use the argument stack. */
    __asm__(
        "vmov %1, %2, %e4\n\t"
        "ldr %1, [%3, %1, lsl #2]\n\t"
        "ldr %2, [%3, %2, lsl #2]\n\t"
        "vmov %e0, %1, %2\n\t"
        "vmov %1, %2, %f4\n\t"
        "ldr %1, [%3, %1, lsl #2]\n\t"
        "ldr %2, [%3, %2, lsl #2]\n\t"
        "vmov %f0, %1, %2"
        : "=&w"(result), "=&r"(first), "=&r"(second)
        : "r"(table), "w"(index)
        : "memory");
    return result;
}

static inline uint32x4_t packed_y_cb(uint32x4_t node)
{
    return vorrq_u32(vandq_u32(vshrq_n_u32(node, 11), vdupq_n_u32(1023)),
                    vshlq_n_u32(vandq_u32(node, vdupq_n_u32(2047)), 16));
}

static inline uint32x4_t rgb_change(const struct lut3d_rgb *lut, uint32x4_t word, unsigned int packed_round,
                                  int bias_r, int bias_b, int bias_g)
{
    const uint32x4_t byte = vdupq_n_u32(255), offset = vdupq_n_u32(8191);
    /* Unsigned arithmetic modulo 2^32 also represents negative products.
     * Split the arithmetic shift out explicitly to preserve the scalar G rounding. */
    uint32x4_t y = vhaddq_u32(vandq_u32(word, byte), vandq_u32(vshrq_n_u32(word, 8), byte));
    uint32x4_t cb = vandq_u32(vshrq_n_u32(word, 16), byte), cr = vshrq_n_u32(word, 24);
    int32x4_t red = vreinterpretq_s32_u32(vmlaq_n_u32(vdupq_n_u32(bias_r - 359 * 128), cr, 359));
    int32x4_t blue = vreinterpretq_s32_u32(vmlaq_n_u32(vdupq_n_u32(bias_b - 454 * 128), cb, 454));
    uint32x4_t green = vmlaq_n_u32(vdupq_n_u32(bias_g - (183 + 88) * 128), cr, 183);
    green = vmlaq_n_u32(green, cb, 88);
    int32x4_t luma = vreinterpretq_s32_u32(y);
    int32x4_t rgb_r = vsraq_n_s32(luma, red, 8);
    int32x4_t rgb_g = vsubq_s32(luma, vshrq_n_s32(vreinterpretq_s32_u32(green), 8));
    int32x4_t rgb_b = vsraq_n_s32(luma, blue, 8);
    int32x4_t zero = vdupq_n_s32(0), max_byte = vdupq_n_s32(255);
    uint32x4_t r = gather(lut->axis[0], vreinterpretq_u32_s32(vminq_s32(vmaxq_s32(rgb_r, zero), max_byte)));
    uint32x4_t g = gather(lut->axis[1], vreinterpretq_u32_s32(vminq_s32(vmaxq_s32(rgb_g, zero), max_byte)));
    uint32x4_t b = gather(lut->axis[2], vreinterpretq_u32_s32(vminq_s32(vmaxq_s32(rgb_b, zero), max_byte)));
    uint32x4_t i0 = vandq_u32(vaddq_u32(vaddq_u32(r, g), b), offset);

    /* Sort the whole entries, including the stride tiebreaker. */
    uint32x4_t hi = vmaxq_u32(r, g), lo = vminq_u32(r, g);
    uint32x4_t mid = vmaxq_u32(lo, b);
    lo = vminq_u32(lo, b);
    uint32x4_t top = vmaxq_u32(hi, mid);
    mid = vminq_u32(hi, mid);
    uint32x4_t stride = vdupq_n_u32(1023);
    uint32x4_t i1 = vaddq_u32(i0, vandq_u32(vshrq_n_u32(top, 13), stride));
    uint32x4_t i2 = vaddq_u32(i1, vandq_u32(vshrq_n_u32(mid, 13), stride));
    uint32x4_t i3 = vaddq_u32(i2, vandq_u32(vshrq_n_u32(lo, 13), stride));
    uint32x4_t f0 = vshrq_n_u32(top, 26), f1 = vshrq_n_u32(mid, 26), f2 = vshrq_n_u32(lo, 26);
    uint32x4_t w0 = vsubq_u32(vdupq_n_u32(32), f0), w1 = vsubq_u32(f0, f1), w2 = vsubq_u32(f1, f2);
    uint32x4_t n0 = gather(lut->nodes, i0), n1 = gather(lut->nodes, i1);
    uint32x4_t n2 = gather(lut->nodes, i2), n3 = gather(lut->nodes, i3);
    /* Luma cannot carry into Cb. Mask the output fields after rounding,
     * including the wrap at the maximum encodable node (2047). */
    uint32x4_t yc = vmlaq_u32(vdupq_n_u32(packed_round), packed_y_cb(n0), w0);
    uint32x4_t rc = vmlaq_u32(vdupq_n_u32(packed_round >> 16), vshrq_n_u32(n0, 21), w0);
    yc = vmlaq_u32(yc, packed_y_cb(n1), w1);
    rc = vmlaq_u32(rc, vshrq_n_u32(n1, 21), w1);
    yc = vmlaq_u32(yc, packed_y_cb(n2), w2);
    rc = vmlaq_u32(rc, vshrq_n_u32(n2, 21), w2);
    yc = vmlaq_u32(yc, packed_y_cb(n3), f2);
    rc = vmlaq_u32(rc, vshrq_n_u32(n3, 21), f2);
    y = vandq_u32(vshrq_n_u32(yc, 7), byte);
    return vorrq_u32(vorrq_u32(y, vshlq_n_u32(y, 8)),
                    vorrq_u32(vshlq_n_u32(vshrq_n_u32(yc, 24), 16), vandq_u32(vshlq_n_u32(rc, 16), vdupq_n_u32(0xff000000))));
}

static inline uint32x4_t apply(uint32x4_t input, uint32x4_t delta)
{
    uint8x16_t bias = vdupq_n_u8(128), d = vreinterpretq_u8_u32(delta), x = vreinterpretq_u8_u32(input);
    return vreinterpretq_u32_u8(vqsubq_u8(vqaddq_u8(x, vqsubq_u8(d, bias)), vqsubq_u8(bias, d)));
}

void FM_Lut3dNeonExact4(const struct lut3d_rgb *lut, unsigned int *words, unsigned int packed_round)
{
    unsigned char *pixels = (unsigned char *)words;
    uint32x4_t input = vreinterpretq_u32_u8(vld1q_u8(pixels));
    uint32x4_t output = apply(input, rgb_change(lut, input, packed_round, 192, 192, 64));
    vst1q_u8(pixels, vreinterpretq_u8_u32(output));
}

static inline uint32x2_t half_means(uint32x4_t a, uint32x4_t b)
{
    uint32x4x2_t lanes = vuzpq_u32(a, b);
    uint32x4_t pairs = vreinterpretq_u32_u8(vhaddq_u8(vreinterpretq_u8_u32(lanes.val[0]),
                                                     vreinterpretq_u8_u32(lanes.val[1])));
    uint32x2x2_t halves = vuzp_u32(vget_low_u32(pairs), vget_high_u32(pairs));
    return vreinterpret_u32_u8(vhadd_u8(vreinterpret_u8_u32(halves.val[0]),
                                       vreinterpret_u8_u32(halves.val[1])));
}

static inline uint16x8_t distances(uint32x4_t x, uint32x4_t mean)
{
    uint8x16_t v = vreinterpretq_u8_u32(x), m = vreinterpretq_u8_u32(mean);
    return vabal_u8(vabdl_u8(vget_low_u8(v), vget_low_u8(m)), vget_high_u8(v), vget_high_u8(m));
}

static inline unsigned int sum_distance(uint16x8_t distance)
{
    uint32x2_t pair = vpaddl_u16(vadd_u16(vget_low_u16(distance), vget_high_u16(distance)));
    return vget_lane_u32(vpadd_u32(pair, pair), 0);
}

/* Passing spans need one lookup. The same packed arithmetic as the scalar
 * kernel costs less here than gathering four copies of each node. */
static inline unsigned int scalar_y_cb(unsigned int node)
{
    return ((node >> 11) & 1023) | ((node & 2047) << 16);
}

static inline __attribute__((always_inline))
unsigned int span_change(const struct lut3d_rgb *lut, unsigned int word, unsigned int round,
                         int bias_r, int bias_b, int bias_g)
{
    int y = ((word & 255) + ((word >> 8) & 255)) >> 1;
    int cb = (int)((word >> 16) & 255) - 128, cr = (int)(word >> 24) - 128;
    unsigned int r = lut->axis[0][__usat(y + ((359 * cr + bias_r) >> 8), 8)];
    unsigned int g = lut->axis[1][__usat(y - ((183 * cr + 88 * cb + bias_g) >> 8), 8)];
    unsigned int b = lut->axis[2][__usat(y + ((454 * cb + bias_b) >> 8), 8)];
    unsigned int i0 = (r + g + b) & 8191;
    unsigned int hi = r > g ? r : g, lo = r > g ? g : r;
    unsigned int mid = lo > b ? lo : b;
    lo = lo > b ? b : lo;
    unsigned int top = hi > mid ? hi : mid;
    mid = hi > mid ? mid : hi;
    unsigned int i1 = i0 + ((top >> 13) & 1023);
    unsigned int i2 = i1 + ((mid >> 13) & 1023);
    unsigned int i3 = i2 + ((lo >> 13) & 1023);
    unsigned int f0 = top >> 26, f1 = mid >> 26, f2 = lo >> 26;
    unsigned int w0 = 32 - f0, w1 = f0 - f1, w2 = f1 - f2;
    unsigned int n0 = lut->nodes[i0], n1 = lut->nodes[i1], n2 = lut->nodes[i2], n3 = lut->nodes[i3];
    unsigned int yc = round - ((round & 255) >> 1) + scalar_y_cb(n0) * w0 + scalar_y_cb(n1) * w1 +
                      scalar_y_cb(n2) * w2 + scalar_y_cb(n3) * f2;
    unsigned int rc = (round >> 16) + (n0 >> 21) * w0 + (n1 >> 21) * w1 + (n2 >> 21) * w2 + (n3 >> 21) * f2;
    unsigned int dy = (yc >> 7) & 255;
    return dy * 257 | ((yc >> 24) << 16) | ((rc << 16) & 0xff000000);
}

/* The internal vector ABI avoids passing Q registers through softfp's
 * integer registers and stack at the two half-span calls. */
static __attribute__((noinline, pcs("aapcs-vfp"))) uint32x4_t render_half(const struct lut3d_rgb *lut, uint32x4_t words, uint32x4_t mean,
                                    unsigned int round)
{
    if (sum_distance(distances(words, mean)) <= lut->sad4)
        return apply(words, vdupq_n_u32(span_change(lut, vgetq_lane_u32(mean, 0), round, 500, 547, 72)));
    return apply(words, rgb_change(lut, words, round - ((round & 255) >> 1), 192, 192, 64));
}

void FM_Lut3dNeonDelta(const struct lut3d_rgb *lut, unsigned int *words, const unsigned int *end,
                      unsigned int round)
{
    unsigned int last_mean = 0, last_delta = 0;
    int valid = 0;
    for (; words != end; words += 8) {
        uint32x4_t a = vreinterpretq_u32_u8(vld1q_u8((const unsigned char *)words));
        uint32x4_t b = vreinterpretq_u32_u8(vld1q_u8((const unsigned char *)(words + 4)));
        uint32x2_t halves = half_means(a, b);
        uint32x2_t both = vreinterpret_u32_u8(vhadd_u8(vreinterpret_u8_u32(halves),
                                                      vreinterpret_u8_u32(vrev64_u32(halves))));
        uint32x4_t mean = vcombine_u32(both, both);
        uint16x8_t distance = vaddq_u16(distances(a, mean), distances(b, mean));
        if (sum_distance(distance) <= lut->sad8) {
            unsigned int key = vget_lane_u32(both, 0);
            /* The immutable table and round are fixed for the row. A repeated
             * mean uses the same lookup even when the underlying words differ. */
            if (!valid || key != last_mean) {
                last_mean = key;
                last_delta = span_change(lut, key, round, 653, 724, 75);
                valid = 1;
            }
            uint32x4_t change = vdupq_n_u32(last_delta);
            a = apply(a, change);
            b = apply(b, change);
        } else {
            a = render_half(lut, a, vdupq_lane_u32(halves, 0), round);
            b = render_half(lut, b, vdupq_lane_u32(halves, 1), round);
        }
        vst1q_u8((unsigned char *)words, vreinterpretq_u8_u32(a));
        vst1q_u8((unsigned char *)(words + 4), vreinterpretq_u8_u32(b));
    }
}
#endif
