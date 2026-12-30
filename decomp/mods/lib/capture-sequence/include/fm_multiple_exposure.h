#ifndef FM_MULTIPLE_EXPOSURE_H
#define FM_MULTIPLE_EXPOSURE_H

#include <stdbool.h>
#include "fm_exposure_blend.h"

/* Stock's MULTIPLE EXPOSURE: choose how its frames are combined and how many
 * it takes. choose is asked when a frame is combined and when the next one is
 * asked for: it fills *blend and returns true, or returns false for stock's
 * own two averaged frames. LEFT (RETRY) on a review then retakes the last
 * frame against the picture before it. Call once, at boot. The camera parts
 * that located the merge define these; a body without one leaves out the
 * features that call them. */
typedef bool (*FM_MultipleExposureChoice)(enum FM_ExposureBlend *blend);
void FM_CaptureSequence_multipleExposure(FM_MultipleExposureChoice choose, int most_frames);

/* Whether MULTIPLE EXPOSURE is the selected drive. */
bool FM_CaptureSequence_multipleExposureDrive(void);
/* The number of the frame on the review page, from 1; 0 outside the drive. */
int FM_CaptureSequence_multipleExposureFrame(void);

#endif
