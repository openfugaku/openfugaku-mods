#ifndef FM_FOCUS_HYPERFOCAL_H
#define FM_FOCUS_HYPERFOCAL_H

#include "fm_event.h"

/* One move to the hyperfocal distance of the aperture the display shows,
 * whatever preset is chosen. snap-focus, which owns the moves, answers with
 * its result; without it nothing moves. UI task. 0 when the move was refused. */
int FM_FocusHyperfocal_request(void);

struct FM_FocusHyperfocalAsked { int *result; };
FM_EVENT(FM_FocusHyperfocalAsked, FM_EVENT_TASK, "the UI task", 0, 0);

#endif
