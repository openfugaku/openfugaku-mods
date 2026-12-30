#ifndef SOFTWARE_ND_EXPOSURE_H
#define SOFTWARE_ND_EXPOSURE_H
#include "planner.h"

/* The electronic exposure `stops` shorter than the set shutter speed, from the
 * camera's own speeds. SOFTWARE_ND_PLAN_EXPOSURE: it has none, or the set speed
 * has no fixed duration. `step` 0 is the set speed. */
int software_nd_expose(int step, unsigned int stops, unsigned int generation, struct software_nd_exposure *output);
#endif
