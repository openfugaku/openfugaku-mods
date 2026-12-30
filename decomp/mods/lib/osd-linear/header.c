/* Keep the checks in sync with framebuffer-xp5/src/emulator_codec.rs. */
#include "fm_linear_osd.h"

static unsigned int rd16(const volatile uint8_t *h)
{
    return h[0] | (unsigned int)h[1] << 8;
}

static unsigned int rd32(const volatile uint8_t *h)
{
    return rd16(h) | rd16(h + 2) << 16;
}

int FM_LinearOSD_decode(const volatile uint8_t *h, uint64_t primary, struct FM_LinearOSD *out)
{
    static const uint8_t magic[8] = {'X', '6', 'O', 'S', 'D', 0, 1, 0};
    for (unsigned int i = 0; i < sizeof magic; ++i)
        if (h[i] != magic[i])
            return 0;
    unsigned int width = rd16(h + 8), height = rd16(h + 10), stride = rd32(h + 12);
    if (!width || width > 4095 || !height || height > 4095 || stride != width * 4)
        return 0;
    unsigned int bytes = stride * height;
    uint64_t recorded = rd32(h + 20) | (uint64_t)rd32(h + 24) << 32;
    if (rd32(h + 16) != bytes || rd32(h + 28) || primary != recorded ||
        !primary || (primary & 3) || primary > (1ull << 35) - bytes)
        return 0;
    *out = (struct FM_LinearOSD){width, height, stride};
    return 1;
}
