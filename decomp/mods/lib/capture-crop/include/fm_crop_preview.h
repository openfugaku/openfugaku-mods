#ifndef FM_CROP_PREVIEW_H
#define FM_CROP_PREVIEW_H

#include <stdint.h>
#include "fm_crop_rect.h"

/* A tightly packed Y0 Y1 Cb Cr preview. The caller owns both buffers.
 * Keep the same bounds and scratch until restore returns. */
struct FM_crop_preview_plane {
    volatile uint32_t *pixels;
    unsigned int width, height;
    struct FM_crop_rect active;
};

unsigned int FM_crop_margin_bytes(struct FM_crop_preview_plane plane);
/* For a caller already preserving the entire canvas. */
void FM_crop_clear_margins(struct FM_crop_preview_plane plane);
int FM_crop_mask_margins(struct FM_crop_preview_plane plane, uint32_t *saved, unsigned int bytes);
void FM_crop_restore_margins(struct FM_crop_preview_plane plane, const uint32_t *saved);

#endif
