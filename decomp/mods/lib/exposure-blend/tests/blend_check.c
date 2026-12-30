#include <assert.h>
#include "fm_exposure_blend.h"

static uint32_t one(enum FM_ExposureBlend blend, uint32_t first, uint32_t second)
{
    uint32_t out = second;
    FM_ExposureBlend_row(blend, &first, &out, &out, 1);
    return out;
}

int main(void)
{
    /* Bytes Y0 Y1 Cb Cr from the low one: luma 0x20 0x30 against 0xf0 0x10. */
    const uint32_t a = 0x7f903020u, b = 0x01a010f0u;
    struct FM_ExposureSeries series = {0, 0, false};
    int frame;

    /* Luma clamps at 255; chroma sums about 128 and clamps at 0. */
    assert(one(FM_ExposureBlend_ADDITIVE, a, b) == 0x00b040ffu);
    assert(one(FM_ExposureBlend_BRIGHT, a, b) == b && one(FM_ExposureBlend_DARK, a, b) == a);
    /* The retained picture wins an equal pair in BRIGHT, the new frame in DARK. */
    assert(one(FM_ExposureBlend_BRIGHT, 0x11112020u, 0x22222020u) == 0x11112020u);
    assert(one(FM_ExposureBlend_DARK, 0x11112020u, 0x22222020u) == 0x22222020u);
    assert(FM_ExposureBlend_averageWeight(2) == 128 && FM_ExposureBlend_averageWeight(9) == 28);

    /* Frame 1 has no blend: there is nothing to retake of it here. */
    assert(!FM_ExposureSeries_retake(&series) && !FM_ExposureSeries_retains(&series));
    assert(FM_ExposureSeries_next(&series, 9) && series.accepted == 1);
    for (frame = 2; frame < 9; ++frame) {
        assert(FM_ExposureSeries_frame(&series) == frame);
        series.reviewed = frame;
        /* A retake leaves the retained picture and the count alone. */
        assert(FM_ExposureSeries_retake(&series) && !FM_ExposureSeries_retains(&series));
        assert(FM_ExposureSeries_next(&series, 9) == (frame < 9) && series.accepted == frame - 1);
        assert(FM_ExposureSeries_frame(&series) == frame);
        series.reviewed = frame;
        assert(FM_ExposureSeries_retains(&series));
        assert(FM_ExposureSeries_next(&series, 9) == (frame < 8) && series.accepted == frame);
    }
    FM_ExposureSeries_end(&series);
    assert(!series.accepted && FM_ExposureSeries_frame(&series) == 2);
    return 0;
}
