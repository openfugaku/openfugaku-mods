/* The electronic level's arithmetic, with no camera in it. */
#ifndef FM_LEVEL_FILTER_H
#define FM_LEVEL_FILTER_H

#include <stdbool.h>
#include <stdint.h>

/* The samples per axis FM_LevelFilter_medians reads. */
#define FM_LEVEL_FILTER_SAMPLES 3

/* The median of each axis's three samples, in x, y, z order. */
void FM_LevelFilter_medians(const int16_t *x, const int16_t *y, const int16_t *z, int32_t medians[3]);

/* Whether sqrt(square_sum), rounded to the nearest integer, lies in low..high.
 * square_sum is x*x + y*y + z*z; low and high are at most 65535. */
bool FM_LevelFilter_magnitudeInRange(uint32_t square_sum, uint32_t low, uint32_t high);

#endif
