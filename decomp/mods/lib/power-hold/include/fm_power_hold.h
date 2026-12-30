#ifndef FM_POWER_HOLD_H
#define FM_POWER_HOLD_H

/* Auto power-off does not turn the camera off while any job holds it.
 * Holds are counted: each successful FM_PowerHold_take is matched by one
 * FM_PowerHold_give, and the stock schedule returns, from the current
 * settings, when the last hold is given. Either may be called from any task. */
int FM_PowerHold_take(void);   /* 0, or -1 when the hold could not start */
void FM_PowerHold_give(void);

/* Gives with no hold outstanding: counted, and otherwise ignored. */
extern volatile unsigned int FM_PowerHold_unbalanced;

/* Activity stock does not see, such as a focus ring turn: auto power-off
 * counts again from the current settings, as after a key press. Nothing
 * changes while a job holds it. From any task. */
void FM_PowerHold_restart(void);

/* USB test setup owns one reference. A standby trial may temporarily
 * surrender that reference without touching any other owner's hold. */
int FM_PowerHold_enableTest(void);
int FM_PowerHold_suspendTest(void); /* 1 if the caller must restore it */

#endif
