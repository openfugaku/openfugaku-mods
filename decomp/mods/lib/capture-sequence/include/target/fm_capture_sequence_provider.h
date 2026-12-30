/* The private boundary between capture-sequence's shared part (series.c) and a
 * platform part. The platform part reads stock and presses its keys; the
 * shared part owns the picture counts, the events and the running series. */
#ifndef FM_CAPTURE_SEQUENCE_PROVIDER_H
#define FM_CAPTURE_SEQUENCE_PROVIDER_H

#include "../fm_capture_sequence.h"

/* Supplied by the platform part, besides FM_CaptureSequence_isSingleFrame.
 * UI task. */

/* The camera shows live view and would take a lens move or a picture now.
 * Every picture, half press, self-timer, image review and lens move begun
 * before is over: a picture has been told as exposed, and as saved unless it
 * got no file. */
bool FM_CaptureSequenceProvider_atRest(void);
/* The shooting display is up, busy or not: no menu, Q, DRIVE screen or
 * presenter's screen covers it, and no movie is being recorded. */
bool FM_CaptureSequenceProvider_shootingDisplay(void);
/* Press the shutter button fully, and let it go. False when the camera did
 * not take the full press; let go all the same. */
bool FM_CaptureSequenceProvider_press(void);
void FM_CaptureSequenceProvider_release(void);

/* Any task. Run `run` on the UI task, after the keys already sent; 0 when queued. */
int FM_CaptureSequenceProvider_post(void (*run)(void));

/* Called by the platform part, each from any task. */

/* The camera has begun a picture: once per picture in STILL IMAGE drive,
 * before its file. In the other drive modes a call does nothing. */
void FM_CaptureSequence_exposed(void);
/* The newest picture has its last file. */
void FM_CaptureSequence_saved(void);

#endif
