#include <assert.h>
#include "fm_exposure_reported_aperture.h"

int main(void)
{
    FM_ReportedAperture sample = {{7}, 1};
    assert(!FM_Exposure_canUseReportedAperture());
    assert(!FM_Exposure_useReportedAperture(sample));
    FM_Exposure_withdrawReportedAperture(sample.mount);
    return 0;
}
