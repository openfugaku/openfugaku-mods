#include "fm_hashed_grain.h"

/* Fuji Xcape 8a8e7682, mod/xt5-setup-category/grain.c. The horizontal
 * coordinate is the packed byte offset, including skipped chroma bytes.
 * Keep the signed range of the six-bit hash without a 16 KiB clamp table. */
static inline int noise(uint32_t key, unsigned int shift)
{
    key = (key ^ (key >> 13)) * 2654435761u;
    key ^= key >> 15;
    return (int)((key & 63u) >> shift) - (32 >> shift);
}

static inline uint8_t adjust(int value)
{
    return value < 0 ? 0 : value > 255 ? 255 : (uint8_t)value;
}

void FM_Grain_row(FM_GrainLook look, uint8_t *pixels, uint32_t pairs, uint32_t y)
{
    const unsigned int shift = look.strong ? 1 : 2;
    const uint32_t step = 73856093u;
    const uint32_t row = (y >> look.large) * 19349663u ^ look.seed;
    const uint32_t stride = (look.large ? 2u : 4u) * step;
    uint32_t x = 0;
    for (uint32_t i = 0; i < pairs; ++i, pixels += 4, x += stride) {
        int left = noise(x ^ row, shift);
        int right = look.large ? left : noise((x + step) ^ row, shift);
        pixels[0] = adjust(pixels[0] + left);
        pixels[1] = adjust(pixels[1] + right);
    }
}
