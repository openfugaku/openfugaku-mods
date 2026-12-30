#ifndef FM_INTERVAL_ENDLESS_H
#define FM_INTERVAL_ENDLESS_H

#include <stdbool.h>

/* An endless NUMBER OF TIMES in stock's INTERVAL TIMER SHOOTING: one more
 * value, drawn as an infinity sign, between 999 and 1. A run then goes on to
 * 65,535 frames, the largest count the camera stores, and the shooting display
 * shows the count of frames alone. Withdrawing it stores 999 in its place.
 * UI task. A body whose stock already has the value, or whose picker is not
 * located, ignores the call. */
void FM_CaptureSequence_intervalEndless(bool offered);

#endif
