#include "fm_exposure_added_photometry.h"
#include "../../include/fm_mod_declarations.h"
#include "fm_photometry_choices.h"
#include "x70_metering.h"

void FM_PhotometryChoices_offerHighlight(bool offered)
{
    FM_Exposure_offerHighlightPhotometry(offered);
}

unsigned int FM_PhotometryChoices_jobFlags(void)
{
    switch (FM_Exposure_requestedPhotometry()) {
    case FM_ADDED_PHOTOMETRY_HIGHLIGHT: return METERING_HIGHLIGHT_JOB_FLAG;
    case FM_ADDED_PHOTOMETRY_RAW: return METERING_RAW_HIGHLIGHT_JOB_FLAG;
    default: return 0;
    }
}
/* lib/metering calls it on the calculation task, on core 1. */
FM_CORE1_CODE(FM_PhotometryChoices_jobFlags);
