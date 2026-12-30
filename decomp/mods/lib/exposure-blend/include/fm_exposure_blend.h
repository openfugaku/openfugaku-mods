#ifndef FM_EXPOSURE_BLEND_H
#define FM_EXPOSURE_BLEND_H

#include <stdbool.h>
#include <stdint.h>

/* How two exposures become one, in X-E4 2.01 UI_MULTI_EXPO_SETTING_* order.
 * ADDITIVE adds luma and keeps chroma centered: Y = clamp(Ya + Yb),
 * C = clamp(Ca + Cb - 128). BRIGHT and DARK keep the frame's pair whose
 * Y0 + Y1 is higher (BRIGHT) or lower (DARK). */
enum FM_ExposureBlend {
    FM_ExposureBlend_ADDITIVE,
    FM_ExposureBlend_AVERAGE,
    FM_ExposureBlend_BRIGHT,
    FM_ExposureBlend_DARK,
    FM_ExposureBlend_COUNT,
};

/* Blend words of packed Y0 Y1 Cb Cr pixels, every blend but AVERAGE. out may
 * be first or second: a pair is written after both are read. */
void FM_ExposureBlend_row(enum FM_ExposureBlend blend, const uint32_t *first, const uint32_t *second,
                          uint32_t *out, uint32_t words);
/* The Q8 weight of frame number `frame` in the running average of 1..frame;
 * the frames before it together weigh 256 less that. */
uint32_t FM_ExposureBlend_averageWeight(int frame);

/* The frames of one multiple exposure. accepted counts those in the retained
 * picture, 0 between sequences; reviewed is the number of the frame whose
 * blend is on review and not yet retained, 0 for none. */
struct FM_ExposureSeries {
    int accepted, reviewed;
    bool retaking;
};
/* The number of the frame about to be blended with the retained picture. */
int FM_ExposureSeries_frame(const struct FM_ExposureSeries *series);
/* The review asked for its last frame again; false with no blend on review. */
bool FM_ExposureSeries_retake(struct FM_ExposureSeries *series);
/* Whether the blend on review joins the retained picture at the next frame:
 * it does unless that frame is a retake. */
bool FM_ExposureSeries_retains(const struct FM_ExposureSeries *series);
/* The next frame is asked for. Returns whether more may follow it, of `most`. */
bool FM_ExposureSeries_next(struct FM_ExposureSeries *series, int most);
void FM_ExposureSeries_end(struct FM_ExposureSeries *series);

#endif
