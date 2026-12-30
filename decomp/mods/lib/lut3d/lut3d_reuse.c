/* FM_Lut3dReuseRow (lut3d.h): the second row of a pair takes the first row's change. Its own file, so a body can
 * place it with the live worker (X-T20: cold text). */
#include "lut3d.h"

#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
#include <arm_neon.h>
#endif

/* On ARM32 the delta walk exists only as the ARMv7-A NEON kernel: lut3d.c keeps the C walk for other
 * architectures. A build that declares no NEON macro (GCC 4.6) has no caller and gets no FM_Lut3dReuseRow. */
#if !defined(__arm__) || (defined(__ARM_NEON) && defined(__ARM_ARCH_7A__))

/* Reuse the correction of the row above.
 * words: row below (input, transformed in place); above_in: the row above
 * before its transform; above_out: the row above after it. Per 8-word span,
 * when the two input rows differ by at most sad8 (the limit the span walk
 * already shares one lookup within), the span takes the row above's change,
 * saturated. Other spans run through the live delta kernel. count is a
 * multiple of 8. */
#if defined(__ARM_NEON) && defined(__ARM_ARCH_7A__)
/* Try one span: the SAD against the row above decides, and the changed words
 * are ready when the sum arrives in a core register, so the in-order core does
 * not wait for it. out - in is added as its positive part and then its negative
 * part, each saturated; one of the two is zero in every byte, so the result is
 * the clamped sum. */
static inline int reuse_span(unsigned int *words, const unsigned int *in, const unsigned int *out,
                             unsigned int limit)
{
    unsigned char *pixels = (unsigned char *)words;
    uint8x16_t w0 = vld1q_u8(pixels), w1 = vld1q_u8(pixels + 16);
    uint8x16_t i0 = vld1q_u8((const unsigned char *)in), i1 = vld1q_u8((const unsigned char *)(in + 4));
    uint8x16_t o0 = vld1q_u8((const unsigned char *)out), o1 = vld1q_u8((const unsigned char *)(out + 4));
    /* 32 absolute differences: at most 8160, so 16-bit lanes hold the sum. */
    uint16x8_t sum = vpadalq_u8(vpaddlq_u8(vabdq_u8(w0, i0)), vabdq_u8(w1, i1));
    uint16x4_t half = vadd_u16(vget_low_u16(sum), vget_high_u16(sum));
    half = vpadd_u16(half, half);
    half = vpadd_u16(half, half);
    w0 = vqsubq_u8(vqaddq_u8(w0, vqsubq_u8(o0, i0)), vqsubq_u8(i0, o0));
    w1 = vqsubq_u8(vqaddq_u8(w1, vqsubq_u8(o1, i1)), vqsubq_u8(i1, o1));
    if (vget_lane_u16(half, 0) > limit) return 0;
    vst1q_u8(pixels, w0);
    vst1q_u8(pixels + 16, w1);
    return 1;
}
#define REUSE_DELTA FM_Lut3dLiveDelta
#else
static unsigned int reuse_sad(const unsigned int *a, const unsigned int *b)
{
    unsigned int total = 0;
    for (unsigned int i = 0; i < 8; ++i)
        for (unsigned int shift = 0; shift < 32; shift += 8) {
            unsigned int x = (a[i] >> shift) & 255, y = (b[i] >> shift) & 255;
            total += x > y ? x - y : y - x;
        }
    return total;
}

static void reuse_apply(unsigned int *words, const unsigned int *in, const unsigned int *out)
{
    for (unsigned int i = 0; i < 8; ++i) {
        unsigned int result = 0;
        for (unsigned int shift = 0; shift < 32; shift += 8) {
            int value = (int)((words[i] >> shift) & 255) + (int)((out[i] >> shift) & 255) -
                        (int)((in[i] >> shift) & 255);
            result |= (unsigned int)(value < 0 ? 0 : value > 255 ? 255 : value) << shift;
        }
        words[i] = result;
    }
}

static int reuse_span(unsigned int *words, const unsigned int *in, const unsigned int *out, unsigned int limit)
{
    if (reuse_sad(words, in) > limit) return 0;
    reuse_apply(words, in, out);
    return 1;
}
#define REUSE_DELTA lut3d_rgb_delta_live
#endif

void FM_Lut3dReuseRow(const struct lut3d_rgb *lut, unsigned int *words, const unsigned int *above_in,
                      const unsigned int *above_out, unsigned int count, unsigned int round)
{
    unsigned int *failing = 0;
    for (unsigned int i = 0; i < count; i += 8) {
        unsigned int *span = words + i;
        if (reuse_span(span, above_in + i, above_out + i, lut->sad8)) {
            if (failing) REUSE_DELTA(lut, failing, span, round);
            failing = 0;
        } else if (!failing) {
            failing = span;
        }
    }
    if (failing) REUSE_DELTA(lut, failing, words + count, round);
}
#undef REUSE_DELTA
#endif
