/* Movie noise reduction. */
#pragma once
#include <stdbool.h>

#include "fm_event.h"

/* The camera is about to apply its movie Video NR level. lowest: it is the
 * lowest the menu offers. A subscriber sets *off to take noise reduction out:
 * the neutral spatial preset and no temporal noise reduction. *off starts
 * false, which keeps stock. */
struct FM_MovieNrLevel { bool lowest; bool *off; };
FM_EVENT(FM_MovieNrLevel, FM_EVENT_TASK, "movie processing", 0, 0);
