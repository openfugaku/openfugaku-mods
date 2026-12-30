#ifndef FM_CARDIO_SHOT_H
#define FM_CARDIO_SHOT_H

/* Provisional, X-Processor Pro and 4 only: the phase of a shot as the storage
 * part sees it, until camera-state answers it. A body that cannot tell does not
 * link a caller. */

/* 1 while a shot is taken or saved, and for a quiet time after it. */
int FM_Cardio_shotWindow(void);
/* 1 while stock counts a capture in progress; not for a stale half press. */
int FM_Cardio_captureActive(void);
/* 1 in idle live view: REC at rest, no half press or capture, outside the shot
 * window and outside REC starting up. */
int FM_Cardio_recIdle(void);
/* The same without sampling: changes nothing and takes microseconds. Any task;
 * a checked write's `proceed` may ask it while it executes. */
int FM_Cardio_recIdlePeek(void);
/* 1 while REC starts up, and for a quiet time after it is ready or after coming
 * back to REC from SET-UP or PLAY. */
int FM_Cardio_recSettling(void);
/* Whoever decides that the camera is about to stop says so (1), or that it stays
 * on after all (0). A settling REC then holds nothing back: a pending save goes
 * out before the power does. */
void FM_Cardio_poweringDown(int down);

#endif
