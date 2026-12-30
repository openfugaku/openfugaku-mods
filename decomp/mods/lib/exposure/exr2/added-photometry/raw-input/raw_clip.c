#include "../../../include/fm_exposure_added_photometry.h"

/* X70 camera calibration 2026-10-20: RAW green clips 357/364 cEV above
 * the still target at ISO200/800. */
int FM_Exposure_rawClipOffset(void) { return 360; }
