/* What four_taps.c and xp4/lanes.c share: the filter's weights, the columns' places and the sums' last step. */
#ifndef FM_MATTE_FOUR_TAPS_H
#define FM_MATTE_FOUR_TAPS_H

#include "fm_matte_inset.h"

enum {
    MATTE_PHASES = 64, MATTE_TAPS = 4, MATTE_UNIT = 128,    /* the weights of a phase add up to MATTE_UNIT */
    MATTE_HALVES = 0x00ff00ff,
};

union matte_weights {
    int16_t each[MATTE_TAPS];
    uint32_t pairs[MATTE_TAPS / 2];         /* the first of a pair in the low half */
};

/* The weights of a layout, by the source position's distance from a pixel in 1/MATTE_PHASES. */
void FM_MatteFourTaps_weights(const struct FM_MatteInset *inset, union matte_weights weights[MATTE_PHASES]);

/* Source pixels per photo pixel along a row, 16.16. */
static inline uint32_t matte_column_step(const struct FM_MatteInset *inset)
{
    return (inset->picture.width << 16) / inset->photo.width;
}

/* A source position in 16.16: the center of column i. */
static inline uint32_t matte_center(uint32_t i, uint32_t step)
{
    return i * step + step / 2 - 32768;
}

/* ---- Steps the Cortex-A7 has instructions for; the plain versions give the same results. ---- */

#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
static inline uint32_t matte_byte(int32_t sum)
{
    uint32_t value;
    __asm__("usat %0, #8, %1, asr #7" : "=r"(value) : "r"(sum));
    return value;
}
static inline uint32_t matte_bytes(uint32_t values)
{
    __asm__("uqsub16 %0, %0, %1\n\tusat16 %0, #8, %0" : "+r"(values) : "r"(0x00400040));
    return values;
}
#else
static inline uint32_t matte_limit(int32_t value)
{
    return value < 0 ? 0 : value > 255 ? 255 : (uint32_t)value;
}
static inline uint32_t matte_byte(int32_t sum)
{
    return matte_limit(sum >> 7);
}
static inline uint32_t matte_bytes(uint32_t values)
{
    return matte_limit((int32_t)(values & 0xffff) - 64) | matte_limit((int32_t)(values >> 16) - 64) << 16;
}
#endif

/* Two sums of 128 x value, offset by half a unit for rounding and by 64 units so that neither
 * half is negative. */
static inline uint32_t matte_narrow(uint32_t sums)
{
    return matte_bytes(sums >> 7 & 0x01ff01ff);
}
enum { MATTE_NARROW_OFFSET = (64 * MATTE_UNIT + MATTE_UNIT / 2) * 0x00010001 };

#endif
