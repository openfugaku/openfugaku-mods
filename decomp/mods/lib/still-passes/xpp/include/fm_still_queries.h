#ifndef FM_STILL_QUERIES_H
#define FM_STILL_QUERIES_H

#include "fm_event.h"
#include "xpp_still_binding.h"
#include "../../include/fm_still_run_events.h"

/* The optional still film table pass identifies prepared LUT captures. */
struct FM_XppFilmTableIsPreparedAsked {
    const FM_XppStillSource *source;
    int *prepared;
    int *answered;
};
FM_EVENT(FM_XppFilmTableIsPreparedAsked, FM_EVENT_TASK, "still pass latch (capture task)", 0, 0);

int FM_XppFilmTableIsPreparedAsk(const FM_XppStillSource *source);

bool FM_XppStillSavedWindow(uint32_t x, uint32_t y, uint32_t width, uint32_t height, FM_StillRect *saved);

/* One run over a main still, or over its small preview before it, around every latch and pass of it. */
struct FM_XppStillRunStarting { bool burst, small; };
FM_EVENT(FM_XppStillRunStarting, FM_EVENT_TASK, "capture task locks", 0, 0);
FM_NOTICE_EVENT(FM_XppStillRunFinished, FM_EVENT_TASK, "capture task locks", 0, 0);

/* The passes of a still are about to read and write its photograph: `bytes` at `pixels`, as the encode names it. Only when at least
 * one pass runs. Closed follows each time, when the last pass is through and before stock goes on (still-passes/xpp/held). */
struct FM_XppStillPlaneOpening { const void *pixels; uint32_t bytes; };
FM_EVENT(FM_XppStillPlaneOpening, FM_EVENT_TASK, "capture task locks", FM_EVENT_MAY_BLOCK, 0);
FM_NOTICE_EVENT(FM_XppStillPlaneClosed, FM_EVENT_TASK, "capture task locks", FM_EVENT_MAY_BLOCK, 0);

/* The most the held memory's borrowers can need, on the UI task. A handler
 * raises *bytes to its own. */
struct FM_XppStillArenaShareAsked { unsigned int *bytes; };
FM_EVENT(FM_XppStillArenaShareAsked, FM_EVENT_TASK, "UI task", 0, 0);

#endif
