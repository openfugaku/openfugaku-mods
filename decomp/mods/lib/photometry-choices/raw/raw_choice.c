#include "fm_exposure_added_photometry.h"
#include "fm_raw_photometry_choice.h"

void FM_PhotometryChoices_offerRawHighlight(bool offered) { FM_Exposure_offerRawPhotometry(offered); }

int FM_PhotometryChoices_rawClipOffset(void) { return FM_Exposure_rawClipOffset(); }
