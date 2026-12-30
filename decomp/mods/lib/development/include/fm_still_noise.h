#ifndef FM_STILL_NOISE_H
#define FM_STILL_NOISE_H

#include <stdbool.h>
#include "fm_event.h"

/* Override the normal color group 1 gain during still development. Borrowed until the subscriber returns. */
struct FM_StillNoiseGain { int *gain; };
FM_EVENT(FM_StillNoiseGain, FM_EVENT_TASK, "still processing", 0, 0);

#endif
