/* The slowest shutter speed Auto ISO uses while the owner's MIN. SHUTTER SPEED is
 * AUTO. Stock derives it from the focal length. Stills only: Movie stays stock.
 * No stock setting and no configuration data is written. */
#ifndef FM_EXPOSURE_AUTO_MIN_SHUTTER_H
#define FM_EXPOSURE_AUTO_MIN_SHUTTER_H

#include <stdbool.h>
#include "fm_auto_min_shutter.h"

/* The rule in use (enum FM_AutoMinShutterChoice), STOCK after every start. From any task. */
int FM_Exposure_autoMinShutter(void);

/* False with nothing changed when there is no such rule. From any task; it counts
 * the next time the camera works out the exposure. It lives in RAM only. */
bool FM_Exposure_setAutoMinShutter(int choice);

#endif
