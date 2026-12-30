#ifndef FM_INPUT_EYE_H
#define FM_INPUT_EYE_H

/* Hold the eye sensor's approach from stock until an eye has stayed at the
 * sensor for a time; an eye that leaves earlier never reaches stock. An eye
 * leaving after stock saw it is passed on at once.
 *
 * milliseconds is asked at each approach; 0 passes it on as stock does. Call
 * once, at boot. The eye sensor part of a body defines this; a body without
 * one leaves out the features that call it. */
typedef unsigned int (*FM_InputEyeDelay)(void);
void FM_Input_eyeHold(FM_InputEyeDelay milliseconds);

#endif
