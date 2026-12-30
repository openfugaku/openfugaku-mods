#include <assert.h>
#include <string.h>
#include "fm_still_quality.h"

int main(void)
{
    struct FM_StillQualityLimits row = {31, {32, 41, 49}, 15000000};
    struct FM_StillQualityLimits scratch = {0};
    assert(!FM_StillQuality_fine(&row, &row));
    assert(FM_StillQuality_fine(&row, &scratch));
    assert(row.scale == 31 && scratch.scale == 16);
    scratch.scale = 31;
    assert(!memcmp(&row, &scratch, sizeof row));
    for (unsigned int i = 0; i < 256; ++i) {
        if (i == 31)
            continue;
        row.scale = i;
        assert(!FM_StillQuality_fine(&row, &scratch));
        assert(scratch.scale == 31 && row.scale == i);
    }
    assert(FM_StillQuality_noiseGain(0) == -1);
    assert(FM_StillQuality_noiseGain(1) == 8);
    assert(FM_StillQuality_noiseGain(2) == 4);
    assert(FM_StillQuality_noiseGain(3) == 0);
    assert(FM_StillQuality_noiseGain(4) == -1);
    assert(FM_StillQuality_noiseGain(~0u) == -1);
    return 0;
}
