#ifndef FM_SURROUND_MASK_H
#define FM_SURROUND_MASK_H

#include "fm_crop_composition.h"
#include "osd_rle.h"
#include "fm_crop_geometry.h"

enum { FM_SURROUND_AUTO_ZOOM = 5 };

enum FM_SurroundStyle { FM_SURROUND_BLACK, FM_SURROUND_DIM, FM_SURROUND_LINE };
struct FM_SurroundMask {
    struct FM_crop_rect area, picture;
    unsigned int color, thickness;
};

int FM_Surround_plan(struct FM_SurroundMask *, unsigned int width, unsigned int height,
                     unsigned int aspect, unsigned int zoom, enum FM_SurroundStyle,
                     const struct FM_CaptureFormatsGeometry *saved);
/* A row has at most two disjoint spans. */
unsigned int FM_Surround_row(void *self, unsigned int y, struct osd_rle_span *out);
#endif
