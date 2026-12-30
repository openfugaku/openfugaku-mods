#ifndef FM_STILL_QUALITY_H
#define FM_STILL_QUALITY_H

#include <stdbool.h>
#include <stdint.h>

struct FM_StillQualityLimits {
    uint32_t scale, retry[3], capacity;
};

/* False leaves both the original and the caller's scratch row alone. */
bool FM_StillQuality_fine(const struct FM_StillQualityLimits *original,
                         struct FM_StillQualityLimits *scratch);
int FM_StillQuality_noiseGain(unsigned int level);

#endif
