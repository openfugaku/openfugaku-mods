#ifndef FM_FOCUS_H
#define FM_FOCUS_H

#include <stdbool.h>
#include <stdint.h>

/* Focus positions are in the mounted lens's own units: compare them only
 * with each other. */

/* Whether the photographer focuses by hand. Autofocus undoes a move at the
 * next half-press. */
bool FM_Focus_isManual(void);

/* Where the lens stands; false, leaving `position` alone, while the lens gives
 * no reading. Stock's value is then 32767 (seen on an X-E2S outside REC and
 * within a series), which is no place to plan or move from. */
bool FM_Focus_position(int16_t *position);

/* For the implementations: stock's value `raw` as a reading. */
static inline bool FM_Focus_reading(int raw, int16_t *position)
{
    const int16_t value = (int16_t)raw;
    if (value == INT16_MAX || value == INT16_MIN) return false;
    *position = value;
    return true;
}
int16_t FM_Focus_infinity(void);

/* UI task. Start a move by `change` units. It may begin after this returns:
 * it has ended when the position changed or FM_Focus_isMoving was true, and
 * FM_Focus_isMoving is false again. */
void FM_Focus_startMove(int16_t change);
bool FM_Focus_isMoving(void);

/* UI task. Forget the last move's amount, before the next picture. */
void FM_Focus_endMove(void);

/* Release stock's manual-focus magnification when the shutter is half-pressed.
 *
 * The interface asks this question at each half-press. A feature that wants the
 * release defines the function and answers whether it is on now; without one
 * the interface changes nothing and stock behaves as it does. */
bool FM_Focus_releaseOnHalfPressEnabled(void);

/* 100 times the F-number the shooting display shows (140 = F1.4), 0 when
 * it shows none. */
unsigned int FM_Focus_fNumber(void);

/* UI task. Stock's depth of field at that F-number, in focus units, for the
 * attached lens at its current focal length (the MF distance bar's width),
 * 0 when the lens gives none. */
int FM_Focus_depthOfField(void);

/* A feature that wants to hear each turn of the focus ring defines this; the
 * body's implementation calls it on the task that reads the lens, after the
 * position changed. Stock posts nothing to its UI while the ring turns. */
void FM_Focus_turned(void);

#endif
