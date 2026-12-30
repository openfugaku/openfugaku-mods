#include "fm_exposure_blend.h"

static uint32_t clamp_byte(int value)
{
    return value < 0 ? 0u : value > 255 ? 255u : (uint32_t)value;
}

/* Y0 + Y1 and Cb + Cr - 128 of two pairs, each byte clamped. */
static uint32_t add_pairs(uint32_t x, uint32_t y)
{
    uint32_t out = 0, k;
    for (k = 0; k < 4; ++k)
        out |= clamp_byte((int)(x >> 8 * k & 0xffu) + (int)(y >> 8 * k & 0xffu) - (k < 2 ? 0 : 128))
            << 8 * k;
    return out;
}

void FM_ExposureBlend_row(enum FM_ExposureBlend blend, const uint32_t *first, const uint32_t *second,
                          uint32_t *out, uint32_t words)
{
    uint32_t column;
    for (column = 0; column < words; ++column) {
        const uint32_t x = first[column], y = second[column];
        const uint32_t luma_x = (x & 0xff) + (x >> 8 & 0xff), luma_y = (y & 0xff) + (y >> 8 & 0xff);
        out[column] = blend == FM_ExposureBlend_ADDITIVE ? add_pairs(x, y) :
                      (luma_x >= luma_y) == (blend == FM_ExposureBlend_BRIGHT) ? x : y;
    }
}

uint32_t FM_ExposureBlend_averageWeight(int frame) { return 256u / (uint32_t)frame; }

int FM_ExposureSeries_frame(const struct FM_ExposureSeries *series)
{
    return (series->accepted < 1 ? 1 : series->accepted) + 1;
}

bool FM_ExposureSeries_retake(struct FM_ExposureSeries *series)
{
    if (!series->reviewed) return false;
    series->retaking = true;
    return true;
}

bool FM_ExposureSeries_retains(const struct FM_ExposureSeries *series)
{
    return series->reviewed && !series->retaking;
}

bool FM_ExposureSeries_next(struct FM_ExposureSeries *series, int most)
{
    if (!series->retaking)
        series->accepted = series->reviewed ? series->reviewed : series->accepted + 1;
    series->reviewed = 0;
    series->retaking = false;
    return FM_ExposureSeries_frame(series) < most;
}

void FM_ExposureSeries_end(struct FM_ExposureSeries *series)
{
    series->accepted = series->reviewed = 0;
    series->retaking = false;
}
