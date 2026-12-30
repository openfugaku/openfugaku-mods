#include "fm_image_resample.h"

void FM_ImageResample_nearest(uint32_t *destination, unsigned int destination_pitch,
                              unsigned int destination_width,
                              unsigned int destination_height, const uint32_t *source,
                              unsigned int source_pitch, unsigned int source_width,
                              unsigned int source_height)
{
    /* 16.16 steps; the first sample sits half a step in. */
    const uint32_t step_x = (uint32_t)(((uint64_t)source_width << 16) / destination_width);
    const uint32_t step_y = (uint32_t)(((uint64_t)source_height << 16) / destination_height);
    uint32_t sample_y = step_y / 2;
    unsigned int x, y;

    for (y = 0; y < destination_height; ++y, sample_y += step_y) {
        const uint32_t *row = source + (sample_y >> 16) * source_pitch;
        uint32_t *out = destination + y * destination_pitch;
        uint32_t sample_x = step_x / 2;
        for (x = 0; x < destination_width; ++x, sample_x += step_x) out[x] = row[sample_x >> 16];
    }
}
