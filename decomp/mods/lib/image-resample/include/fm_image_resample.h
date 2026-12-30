#ifndef FM_IMAGE_RESAMPLE_H
#define FM_IMAGE_RESAMPLE_H

#include <stdint.h>

/* Scale a source image of 32-bit pixels to the destination's size, taking
 * for each destination pixel the source pixel whose area holds its center.
 * Pitches count pixels. Pixels are copied as they are, in any channel order. */
void FM_ImageResample_nearest(uint32_t *destination, unsigned int destination_pitch,
                              unsigned int destination_width,
                              unsigned int destination_height, const uint32_t *source,
                              unsigned int source_pitch, unsigned int source_width,
                              unsigned int source_height);

#endif
