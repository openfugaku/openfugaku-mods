#ifndef FM_CARDIO_LIVE_VIEW_H
#define FM_CARDIO_LIVE_VIEW_H

/* Provisional, until camera-state answers it, and not on the X-Processor 5: 1
 * in idle live view, when reading many files in the background disturbs neither
 * a shot nor stock. With `menu`, also with the shooting menu open. A camera
 * that cannot tell does not link a caller. */
int FM_Cardio_liveViewIdle(int menu);

#endif
