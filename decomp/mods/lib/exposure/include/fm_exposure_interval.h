#ifndef FM_EXPOSURE_INTERVAL_H
#define FM_EXPOSURE_INTERVAL_H

#include <stdbool.h>
#include <stdint.h>

/* Automatic exposure while an interval timer shooting run is under way. */
struct FM_ExposureInterval {
    /* Publish each brightness as the mean of the frames taken so far in the
     * run plus this percent of its difference from it; 0 leaves it as metered. */
    uint8_t smoothing_weight;
    /* Where the camera chooses the shutter speed, no exposure longer than the
     * interval. Sensitivity is unchanged, so a scene too dark for it is
     * underexposed. */
    bool within_interval;
};
/* Task context; takes effect at the next exposure decision. */
void FM_Exposure_interval(const struct FM_ExposureInterval *setting);
/* Which parts of the setting the body applies; it ignores the others. */
bool FM_Exposure_intervalSmoothingSupported(void);
bool FM_Exposure_intervalLimitSupported(void);

#endif
