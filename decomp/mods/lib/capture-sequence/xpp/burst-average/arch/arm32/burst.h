#ifndef BURST_AVERAGE_XPP_H
#define BURST_AVERAGE_XPP_H
#include "x70_image_merge.h"

/* burst.c     the button, the frames and their records
 * settings.c  what the camera shoots with
 * place.c     moves a frame into the first frame's place
 * merge.c     stock's merge engine as the averaging tree's transfer */

int FM_BurstAverage_wanted(void);

/* x70_image_weighted_transfer on stock's merge engine. Record task only. */
int FM_BurstAverage_transfer(void *context, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int a_weight, unsigned int b_weight, int copy);

/* The first frame, and memory of FM_STILL_ALIGN_LUMA_BYTES * 2 +
 * FM_STILL_ALIGN_SCRATCH_BYTES. 0, or a negative error. Record task only. */
int FM_BurstAverage_placeReference(const struct x70_image_plane *first, unsigned char *work);
enum { IN_PLACE, MOVED, NO_MATCH };
/* IN_PLACE: use `frame` as it is; MOVED: the moved frame is in `output`;
 * NO_MATCH: leave it out. Negative: an error. */
int FM_BurstAverage_place(const struct x70_image_plane *frame, const struct x70_image_plane *output);
#endif
