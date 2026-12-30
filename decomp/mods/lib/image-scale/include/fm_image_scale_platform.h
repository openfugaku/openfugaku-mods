#ifndef FM_IMAGE_SCALE_PLATFORM_H
#define FM_IMAGE_SCALE_PLATFORM_H
#include "fm_image_scale.h"

/* Provided by the body's implementation; jobs are checked. */
int FM_ImageScalePlatform_run(const struct FM_ImageScaleJob *job, unsigned int inset_x, unsigned int inset_y,
                              unsigned int milliseconds);

#endif
