#ifndef FM_ASPECT_MARGINS_H
#define FM_ASPECT_MARGINS_H

#include "fm_aspect_bounds.h"

/* FM_aspect_fit for an encoder that needs identical aligned margins and a new
 * height calculated from the retained width. */
static inline int FM_aspect_fit_margins(struct FM_crop_rect *r, unsigned int w, unsigned int h,
                                        unsigned int horizontal, unsigned int vertical)
{
    unsigned int width = r->width, height = r->height;
    unsigned int across = width * h, down = height * w;
    if (across > down) {
        unsigned int unit = 2 * h * horizontal;
        unsigned int margin = (across - down + unit - 1) / unit * horizontal;
        if (2 * margin >= width) return 0;
        width -= 2 * margin;
    }
    if (across != down) {
        height = FM_aspect_nearest(width * h, w, vertical);
        if (height > r->height) return 0;
    }
    if (!width || !height) return 0;
    r->left += ((r->width - width) / 2) & ~1u;
    r->top += ((r->height - height) / 2) & ~1u;
    r->width = width;
    r->height = height;
    return 1;
}

#endif
