#ifndef FM_STILL_COLOR_MEMORY_H
#define FM_STILL_COLOR_MEMORY_H

#include "../../../include/fm_still_run_events.h"

/* How core 1 shared the rows is known when the run has finished. */
void FM_StillColorRunFinished(const struct FM_StillRunFinished *);

#define FM_STILL_HAS_COLOR 1
#define FM_STILL_COLOR_STOCK_EFFECT 0
#define FM_STILL_COLOR_FILM_LOOKS 0
#define FM_STILL_COLOR_PREVIEWS 0
#define FM_STILL_COLOR_LIVE_VIEW 0
#define FM_STILL_COLOR_CONVERTS 0
#define FM_STILL_COLOR_MEMORY .storage = 0u
#define FM_STILL_COLOR_ALSO(name) FM_ON(FM_StillRunFinished, FM_StillColorRunFinished)

#endif
