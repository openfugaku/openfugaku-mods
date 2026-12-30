#ifndef FM_STILL_CAPTURE_CHAIN_H
#define FM_STILL_CAPTURE_CHAIN_H

#include "fm_event.h"
#include "../../include/fm_still_passes.h"

/* XP5 collects pass declarations before the first qualified JPEG. Subscribers
 * register synchronously under the provider lock, before the chain is used. */
struct FM_StillXP5RegisterPasses { FM_StillChain *chain; };
FM_EVENT(FM_StillXP5RegisterPasses, FM_EVENT_TASK, "XP5 still provider lock", 0, 0);

#endif
