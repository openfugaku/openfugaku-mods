#include "lut3d_dense.h"

#define Y_STEP (256u >> LUT3D_DENSE_Y_BITS)
#define CB_STEP (256u >> LUT3D_DENSE_CB_BITS)
#define CR_STEP (256u >> LUT3D_DENSE_CR_BITS)

void FM_Lut3dDenseExpand(unsigned int *table, const struct lut3d_rgb *lut)
{
    for (unsigned int cr = CR_STEP / 2; cr < 256; cr += CR_STEP)
        for (unsigned int cb = CB_STEP / 2; cb < 256; cb += CB_STEP)
            for (unsigned int y = Y_STEP / 2; y < 256; y += Y_STEP)
                *table++ = FM_Lut3dSampleWord(lut, y | y << 8 | cb << 16 | cr << 24);
}

#if !defined(__arm__)
static unsigned int apply(unsigned int word, unsigned int delta)
{
    unsigned int output = 0;
    for (unsigned int shift = 0; shift < 32; shift += 8) {
        int base = (int)((word >> shift) & 255);
        int change = (int)(((delta >> shift) & 255) ^ 128u) - 128;
        int value = base + change;
        output |= (unsigned int)(value < 0 ? 0 : value > 255 ? 255 : value) << shift;
    }
    return output;
}

static unsigned int chroma_index(unsigned int word)
{
    unsigned int cb = ((word >> 16) & 255) / CB_STEP;
    unsigned int cr = (word >> 24) / CR_STEP;
    return (cb | cr << LUT3D_DENSE_CB_BITS) << LUT3D_DENSE_Y_BITS;
}

void FM_Lut3dDenseMean(const unsigned int *table, unsigned int *words, const unsigned int *end)
{
    for (; words != end; ++words) {
        unsigned int word = *words;
        unsigned int y = ((word & 255) + ((word >> 8) & 255)) / (2 * Y_STEP);
        *words = apply(word, table[chroma_index(word) | y]);
    }
}

void FM_Lut3dDensePair(const unsigned int *table, unsigned int *words, const unsigned int *end)
{
    for (; words != end; ++words) {
        unsigned int word = *words;
        unsigned int chroma = chroma_index(word);
        unsigned int first = table[chroma | (word & 255) / Y_STEP];
        unsigned int second = table[chroma | ((word >> 8) & 255) / Y_STEP];
        /* Bias to unsigned lanes, take their floor average without carrying
         * across lanes, then restore the signed representation. */
        const unsigned int sign = 0x80808080u;
        unsigned int a = first ^ sign, b = second ^ sign;
        unsigned int average = ((a & b) + (((a ^ b) >> 1) & ~sign)) ^ sign;
        unsigned int delta = (average & 0xffff0000u) | (first & 255) | ((second & 255) << 8);
        *words = apply(word, delta);
    }
}
#endif
