/* Fuji Xcape 8a8e7682, mod/xt5-setup-category/tone.c. The preset order
 * includes two flash looks that keep black and the midtones neutral. */
#include <stdint.h>
#include "fm_tone_presets.h"

enum { FLASH_WEAK = 7, FLASH_STRONG, SPAN = 96 };

int FM_Tone_active(FM_ToneLook look)
{
    return (unsigned int)look.vignette < X70_TONE_VIGNETTE_GRADES &&
           (unsigned int)look.rolloff < X70_TONE_ROLLOFF_GRADES &&
           (unsigned int)look.split < FM_TONE_PRESETS &&
           (look.vignette || look.rolloff || look.split);
}

/* The emerald vector (-65, -111) is Q7. Apply a quadratic shoulder and
 * round once. STRONG also fades in over the lowest eight luma codes. */
static unsigned int flash_center(unsigned int y, unsigned int magnitude, int strong)
{
    if (y >= SPAN)
        return 128;
    unsigned int fade = strong && y < 8 ? y : 8;
    uint64_t weight = (strong ? 77ull : 60ull) * y * (SPAN - y) * (SPAN - y) * fade;
    const unsigned int unit = 256u * SPAN * SPAN * 128u * 8u;
    return 128u - (unsigned int)((weight * magnitude + unit / 2) / unit);
}

int FM_Tone_prepare(FM_ToneLook look, unsigned int aperture_100, unsigned int width,
                    unsigned int height, struct x70_tone_tables *tables)
{
    static const struct { uint8_t strength, low, high; } split[FM_TONE_PRESETS] = {
        {0, 4, 1}, {1, 4, 1}, {2, 4, 1}, {1, 5, 2}, {2, 5, 2},
        {1, 3, 7}, {1, 6, 1}, {1, 3, 0}, {1, 3, 0},
    };
    if (!FM_Tone_active(look))
        return 0;
    const unsigned int index = (unsigned int)look.split;
    const struct x70_tone_settings settings = {
        .vignette = look.vignette, .rolloff = look.rolloff,
        .shadow = split[index].strength, .shadow_hue = split[index].low,
        .highlight = index >= FLASH_WEAK ? 0 : split[index].strength,
        .highlight_hue = split[index].high,
    };
    if (!x70_tone_prepare(&settings, 0, aperture_100, width, height, tables))
        return 0;
    if (index >= FLASH_WEAK) {
        for (unsigned int y = 0; y < 256; ++y) {
            unsigned int cb = flash_center(y, 65, index == FLASH_STRONG);
            unsigned int cr = flash_center(y, 111, index == FLASH_STRONG);
            unsigned int scale = tables->chroma[y] & 511u;
            tables->chroma[y] = scale | cb << 16 | cr << 24;
            for (unsigned int sum = 2 * y; sum <= 2 * y + 1 && sum < 511; ++sum) {
                int bias = 128 - 128 * (int)scale;
                tables->sums[sum].cb = bias + 256 * (int)cb;
                tables->sums[sum].cr = bias + 256 * (int)cr;
            }
        }
    }
    return 1;
}
