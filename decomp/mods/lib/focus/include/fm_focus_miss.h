#ifndef FM_FOCUS_MISS_H
#define FM_FOCUS_MISS_H

#include "fm_event.h"

/* Choose where the lens rests when single autofocus finds nothing. The events run on the autofocus task, and without
 * an answer stock's behavior is unchanged. The body drives the lens to the answer as it drives any target. */

#define FM_FOCUS_NO_POSITION 0x7fff     /* the lens position is unknown */
#define FM_FOCUS_FRAMES 3               /* frames are 0 to 2 */

/* Where the lens is now: its position in its own units (FM_FocusMiss_position is a signed 16-bit value) and frame. */
int FM_FocusMiss_position(void);
int FM_FocusMiss_frame(void);

/* A half-press begins for the body's focus request `item`, before the lens moves. */
struct FM_FocusPressStarting {
    int item;
};
FM_EVENT(FM_FocusPressStarting, FM_EVENT_TASK, "autofocus task", 0, 0);

/* Autofocus found nothing. Answer with the position and frame to rest at.
 * X-Processor 4 fills in its default position, where stock is about to drive
 * the lens, has no frame, and keeps an answer inside the limits stock used for
 * this search, which include the user's AF RANGE LIMITER. It does not ask when
 * stock leaves the lens at a position it chose from the picture: a best guess
 * after a poor peak, or the distance estimated from a detected subject. */
struct FM_FocusMissed {
    int start;                  /* where the lens was when the half-press's autofocus began, or
                                 * FM_FOCUS_NO_POSITION where the body does not say */
    int *position, *frame;
    int *answered;
};
FM_EVENT(FM_FocusMissed, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The body reports the position of a half-press that found nothing. Answer to report another. */
struct FM_FocusMissReported {
    int *position;
    int *answered;
};
FM_EVENT(FM_FocusMissReported, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The half-press's lens work is over. */
struct FM_FocusPressEnding {
    int item;
    int arrived;                /* 1: focus, iris and the drive all completed */
};
FM_EVENT(FM_FocusPressEnding, FM_EVENT_TASK, "autofocus task", 0, 0);

/* Whether the body recorded focus as found for a request. */
int FM_FocusMiss_found(int item);

#endif
