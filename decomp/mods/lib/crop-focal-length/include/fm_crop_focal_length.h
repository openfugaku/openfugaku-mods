#ifndef FM_CROP_FOCAL_LENGTH_H
#define FM_CROP_FOCAL_LENGTH_H

#include <stddef.h>
#include <stdint.h>

/* The 35 mm-equivalent focal length a centered crop gives, in whole
 * millimeters rounded to nearest: the lens's own equivalent, in hundredths
 * of a millimeter, times the crop factor, in hundredths. Zero when the lens
 * focal length is unknown (zero). */
uint32_t FM_CropFocalLength_equivalent(uint32_t lens_hundredths, unsigned int zoom_hundredths);

/* The option caption for a crop factor, as Fujifilm shows focal lengths:
 * "49mm (1.40x)" with a known lens focal length, "1.40x" without. 1.00x
 * with a known focal length is the lens's own equivalent, "35mm". Writes at
 * most capacity bytes including the terminator and returns the length, or
 * zero (and an empty string) when it does not fit. */
size_t FM_CropFocalLength_label(char *out, size_t capacity, uint32_t lens_hundredths,
                                unsigned int zoom_hundredths);

#endif
