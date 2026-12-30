#include "fm_exposure_reported_aperture.h"

/* Only a selected, checked provider exports this port. Other exposure
 * operations can still be selected independently on the same body. */
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include("target/fm_exposure_reported_port.h")
#include "target/fm_exposure_reported_port.h"
#else
static bool FM_ExposureReportedPort_available(void) { return false; }
static bool FM_ExposureReportedPort_use(FM_ReportedAperture sample)
{
    (void)sample;
    return false;
}
static void FM_ExposureReportedPort_withdraw(FM_LensMount mount) { (void)mount; }
#endif

bool FM_Exposure_canUseReportedAperture(void)
{
    return FM_ExposureReportedPort_available();
}

bool FM_Exposure_useReportedAperture(FM_ReportedAperture sample)
{
    return FM_ExposureReportedPort_use(sample);
}

void FM_Exposure_withdrawReportedAperture(FM_LensMount mount)
{
    FM_ExposureReportedPort_withdraw(mount);
}
