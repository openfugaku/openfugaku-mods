#ifndef FM_IMAGE_COMBINATION_PLATFORM_H
#define FM_IMAGE_COMBINATION_PLATFORM_H
#include "fm_image_combination.h"

/* Provided by the body's implementation; jobs are checked. */
int FM_ImageCombinationPlatform_start(const struct FM_ImageCombination *job);
int FM_ImageCombinationPlatform_startBlend(const struct FM_ImageCombinationBlend *job);
int FM_ImageCombinationPlatform_poll(void);
int FM_ImageCombinationPlatform_wait(unsigned int milliseconds);

#endif
