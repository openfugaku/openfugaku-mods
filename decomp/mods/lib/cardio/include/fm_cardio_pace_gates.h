/* What the boot pump asks the camera until camera-state, power and input
 * answer it. Only a camera whose wiring selects the pump has them. */
#ifndef FM_CARDIO_PACE_GATES_H
#define FM_CARDIO_PACE_GATES_H

int FM_CardioPace_poweringOff(void);
/* A stock menu, picker or custom screen is open. */
int FM_CardioPace_menuOpen(void);
/* Send one UI key; 0 when queued. */
int FM_CardioPace_sendKey(unsigned int code);

#endif
