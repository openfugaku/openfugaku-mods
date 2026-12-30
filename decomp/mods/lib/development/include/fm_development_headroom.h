#ifndef FM_DEVELOPMENT_HEADROOM_H
#define FM_DEVELOPMENT_HEADROOM_H

#include <stdbool.h>

/* The headroom view: live view in a flat log tone with equal white balance
 * gains and neutral color, so the brightest areas show how close they are to
 * the end of the RAW range. Stills, their settings and stock's own live
 * parameters stay as they are, and another live view change (F-Log) goes
 * before it. */

/* Ask for the headroom view, or give live view back. It shows from the next
 * time stock publishes its live parameters. */
void FM_Development_setHeadroomView(bool shown);
/* Have stock publish them now. Returns 0, or a negative number when the
 * camera does not take the request in its present state. */
int FM_Development_refreshHeadroomView(void);
/* Whether a press may change the view now. */
bool FM_Development_headroomViewReady(void);

#endif
