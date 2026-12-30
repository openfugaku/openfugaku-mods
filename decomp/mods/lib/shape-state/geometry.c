#include "fm_aspect_catalog.h"

#if defined(A7_CARD_TARGET) && defined(__arm__) && !defined(XP4_TARGET)
/* XPP still effects select the encoder window on the compression task. */
#pragma GCC target("general-regs-only")
#endif
#include "fm_aspect_bounds.h"

static int result_of(int found, const struct FM_crop_rect *r, struct image_aspect_bounds *result)
{
    if (found) *result = (struct image_aspect_bounds){r->left, r->top, r->width, r->height};
    return found;
}

int image_aspect_bounds_for(image_aspect_ratio_t aspect_ratio, unsigned int width, unsigned int height,
                            unsigned int x_alignment, unsigned int y_alignment,
                            struct image_aspect_bounds *result)
{
    struct FM_crop_rect r;
    return result && result_of(FM_aspect_bounds(&r, aspect_ratio.width, aspect_ratio.height, width, height,
                                                x_alignment, y_alignment), &r, result);
}

int image_aspect_encoder_window(image_aspect_ratio_t aspect_ratio, unsigned int width, unsigned int height,
                                struct image_aspect_bounds *window)
{
    struct FM_crop_rect r;
    return result_of(FM_aspect_encoder_window(&r, aspect_ratio.width, aspect_ratio.height, width, height),
                     &r, window);
}
