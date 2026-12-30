#ifndef FM_FEATURE_EVENTS_H
#define FM_FEATURE_EVENTS_H

#include "fm_event.h"

/* Emitted after the hidden set changes: SETTINGS.JSN loaded or a choice on
 * the page. A gate that holds state (a published list, a stock setting it
 * owns) reapplies it here; gates read on use need nothing. */
FM_NOTICE_EVENT(FM_FeaturesChanged, FM_EVENT_TASK, "emitter locks", FM_EVENT_MAY_SCHEDULE, 0);

#endif
