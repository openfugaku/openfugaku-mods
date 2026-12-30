/* The two inner loops of bilinear.c: arch/arm32/kernel.S on a 32-bit camera, the same arithmetic in its C elsewhere.
 *
 * A blended line holds signed 16-bit samples, 256 value - 32640: the luma line one a pixel, the chroma line Cb and Cr
 * a pair. A packed word is blended two samples at a time, each in its half of a register, so a carry or borrow of the
 * low one moves the high one by 1/256 of a level; the range -32640 .. 32640 leaves room for that. Two samples weighted
 * w0 + w1 = 32767 sum to 2^23 value in one signed 32-bit word (smlad) once MATTE_ROUND has taken the 32640 back and
 * added one half. */
#ifndef FM_MATTE_INSET_KERNEL_H
#define FM_MATTE_INSET_KERNEL_H

#include <stdint.h>

#define MATTE_LINE_BIAS 0x80808080u     /* -32640 in each half */
#define MATTE_ROUND 0x3fff8080u         /* 32640 * 32767 + (1 << 22) */

/* One output pair (24 bytes, kernel.S loads all six words): byte offsets of the first of two neighbours in the chroma
 * line and in the luma line for each of the two pixels, each with its weights (w0 | w1 << 16). */
struct matte_column {
    uint32_t chroma, chroma_weights, luma0, luma0_weights, luma1, luma1_weights;
};

/* `pairs` pairs of the packed rows `top` and `bottom`, blended by f / 256 (0 .. 256), to the two lines. */
void matte_blend_rows(const uint32_t *top, const uint32_t *bottom, int16_t *luma, int16_t *chroma, uint32_t f,
                      uint32_t pairs);
/* `pairs` packed output pairs from the two lines. */
void matte_scale_row(const struct matte_column *columns, const int16_t *luma, const int16_t *chroma, uint32_t *out,
                     uint32_t pairs);

#endif
