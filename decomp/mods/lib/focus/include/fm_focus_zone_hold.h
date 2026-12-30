/* Focus service extension: zone AF-C without a detected subject stays on one subject. */
#ifndef FM_FOCUS_ZONE_HOLD_H
#define FM_FOCUS_ZONE_HOLD_H

#include <stdint.h>

/* STICKY lets go of a lost subject sooner and moves along it toward the middle of the frame. OFF leaves stock's choice. */
enum { FM_FOCUS_ZONE_HOLD_OFF, FM_FOCUS_ZONE_HOLD_STICKY, FM_FOCUS_ZONE_HOLD_VERY_STICKY };

/* Before this stock is untouched. Returns 0, or -1 for a mode that does not exist. */
int FM_FocusZoneHold_start(uint32_t mode);
/* Returns 1, or 0 and changes nothing for a mode that does not exist. */
int FM_FocusZoneHold_setMode(uint32_t mode);
uint32_t FM_FocusZoneHold_mode(void);
/* Call from the idle loop: learns between half-presses what the gyro says when the camera is still. */
void FM_FocusZoneHold_idle(void);

#endif
