#ifndef FM_EXPOSURE_REPORTED_APERTURE_H
#define FM_EXPOSURE_REPORTED_APERTURE_H

#include <stdbool.h>
#include "fm_lens_observation.h"

/* Use the mounted lens's measured aperture for metering until withdrawal,
 * removal or a fresh startup exchange. A stale sample leaves stock untouched.
 * A reported aperture is a reference to an observation, never an f-number. */
bool FM_Exposure_canUseReportedAperture(void);
bool FM_Exposure_useReportedAperture(FM_ReportedAperture sample);
void FM_Exposure_withdrawReportedAperture(FM_LensMount mount);
#endif
