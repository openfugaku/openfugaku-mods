#ifndef FM_EXPOSURE_MIN_SHUTTER_H
#define FM_EXPOSURE_MIN_SHUTTER_H

#include <stdbool.h>

/* AUTO at the end of stock's ISO AUTO > MIN. SHUTTER SPEED list, stored with
 * the camera's own settings. With AUTO chosen, slowest answers the slowest
 * speed automatic exposure may use, as Tv x 100, for the lens's focal length
 * in mm; it is asked at every exposure decision, on stock's tasks, and never
 * for 0 mm (no lens data: stock's 1/60 applies). Call once, at boot. A body
 * whose list is not located has no part that defines these. */
typedef int (*FM_ExposureMinShutter)(unsigned int focal_mm);
void FM_Exposure_minShutterAuto(FM_ExposureMinShutter slowest);
/* Show or hide AUTO in the list; a camera left at a hidden AUTO uses 1/60. */
void FM_Exposure_minShutterAutoOffer(bool offered);

#endif
