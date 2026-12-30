#ifndef FM_EXPOSURE_REPORTED_PORT_H
#define FM_EXPOSURE_REPORTED_PORT_H

#include <stdbool.h>
#include "fm_lens_observation.h"

bool FM_ExposureReportedPort_available(void);
bool FM_ExposureReportedPort_use(FM_ReportedAperture sample);
void FM_ExposureReportedPort_withdraw(FM_LensMount mount);
#endif
