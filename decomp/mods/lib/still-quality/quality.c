#include "fm_still_quality.h"

bool FM_StillQuality_fine(const struct FM_StillQualityLimits *original,
                         struct FM_StillQualityLimits *scratch)
{
    if (!original || !scratch || original == scratch || original->scale != 31)
        return false;
    *scratch = *original;
    scratch->scale = 16;
    return true;
}

int FM_StillQuality_noiseGain(unsigned int level)
{
    /* OFF leaves the stock gain in force. Only group 1 changes at -5 through -7. */
    static const int gains[] = {-1, 8, 4, 0};
    return level < sizeof gains / sizeof gains[0] ? gains[level] : -1;
}
