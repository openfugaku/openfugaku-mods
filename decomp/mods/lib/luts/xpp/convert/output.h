#ifndef FM_LUT_CONVERT_OUTPUT_H
#define FM_LUT_CONVERT_OUTPUT_H

#include <stdint.h>
#include "../../include/lut_catalog.h"

enum FM_LutConvertMode {
    FM_LUT_HARDWARE,
    FM_LUT_RESIDUAL,
    FM_LUT_STILL_N,
};

enum {
    FM_LUT_CONVERT_RECIPE_BYTES = 2048,
    FM_LUT_CONVERT_NODES = 17 * 17 * 17,
    FM_LUT_CONVERT_HEADER_BYTES = 16,
};

struct FM_LutCandidate {
    enum FM_LutConvertMode mode;
    uint8_t channels; /* 1 for a combined curve, 3 for independent curves */
    int16_t matrix[9];
    uint16_t points[3][28];
    const uint32_t *nodes;
};

uint32_t FM_Lut_packResidual(const float target[3], const float coords[3]);
void FM_Lut_render(const struct FM_LutCandidate *candidate,
                   const uint16_t address[3], double rgb[3]);
double FM_Lut_deltaE(const double a[3], const double b[3]);

/* Returns the number of bytes, excluding the terminating NUL, or 0 on error.
 * The caller supplies the stem as the title when the source has none. */
unsigned FM_Lut_encodeRecipe(char out[FM_LUT_CONVERT_RECIPE_BYTES], const char *title,
                             enum lut_input input, const struct FM_LutCandidate *still,
                             const struct FM_LutCandidate *live);
void FM_Lut_companionHeader(unsigned char out[FM_LUT_CONVERT_HEADER_BYTES],
                             uint32_t recipe_crc, uint32_t nodes_crc);

#endif
