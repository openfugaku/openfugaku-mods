#ifndef FM_ASPECT_BOUNDS_H
#define FM_ASPECT_BOUNDS_H

#include "fm_crop_rect.h"

/* Frame sides <= 16384, ratio sides <= 65535, steps <= 256. Even the
 * largest product plus a rounding offset fits in 32 bits. */
static inline unsigned int FM_aspect_nearest(unsigned int product, unsigned int divisor,
                                             unsigned int step)
{
    unsigned int unit = divisor * step;
    return (product + unit / 2) / unit * step;
}

/* Shrinks r to the largest centered w:h window inside it, for an encoder that
 * aligns the side it shortens. Inputs and steps are nonzero and bounded by the
 * caller. Returns 0 when nothing is left. */
static inline int FM_aspect_fit(struct FM_crop_rect *r, unsigned int w, unsigned int h,
                                unsigned int horizontal, unsigned int vertical)
{
    unsigned int width = r->width, height = r->height;
    if (width * h > height * w) {
        width = FM_aspect_nearest(height * w, h, horizontal);
        if (width > r->width) width = r->width - r->width % horizontal;
    } else {
        height = FM_aspect_nearest(width * h, w, vertical);
        if (height > r->height) height = r->height - r->height % vertical;
    }
    if (!width || !height) return 0;
    r->left += ((r->width - width) / 2) & ~1u;
    r->top += ((r->height - height) / 2) & ~1u;
    r->width = width;
    r->height = height;
    return 1;
}

/* The centered crop of a width x height frame to aspect_width:aspect_height, its sides in the
 * given steps. 0 for a ratio or frame out of range. */
static inline int FM_aspect_bounds(struct FM_crop_rect *out, unsigned int aspect_width, unsigned int aspect_height,
                                   unsigned int width, unsigned int height,
                                   unsigned int horizontal, unsigned int vertical)
{
    struct FM_crop_rect r = {0, 0, width, height};
    if (!aspect_width || !aspect_height || !width || !height || width > 16384 || height > 16384 ||
        !horizontal || !vertical || horizontal > 16 || vertical > 16 ||
        !FM_aspect_fit(&r, aspect_width, aspect_height, horizontal, vertical))
        return 0;
    *out = r;
    return 1;
}

/* The JPEG encoder's window for that crop of a stock still: the width a multiple of 16, the
 * height a multiple of 8 and the left edge a multiple of 8, which is the encoder's x step. 0
 * when the ratio is out of range or leaves the size unchanged. */
static inline int FM_aspect_encoder_window(struct FM_crop_rect *out, unsigned int aspect_width,
                                           unsigned int aspect_height, unsigned int width, unsigned int height)
{
    if (!FM_aspect_bounds(out, aspect_width, aspect_height, width, height, 16, 8) ||
        (out->width == width && out->height == height)) return 0;
    out->left &= ~7u;
    return 1;
}

#endif
