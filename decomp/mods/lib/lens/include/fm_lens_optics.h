/* The optical state of the lens on the camera, as stock keeps it. */
#ifndef FM_LENS_OPTICS_H
#define FM_LENS_OPTICS_H

#include <stdint.h>

/* The focal length the lens is set to now, in hundredths of a millimeter; it
 * moves in the steps the lens reports. 0 when no lens reports one: no lens,
 * or an adapter without contacts. Callable from any task; never waits. */
uint32_t FM_Lens_focalLength(void);

#endif
