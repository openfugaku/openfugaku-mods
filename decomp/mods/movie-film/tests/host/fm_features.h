/* The HIDE FEATURES row of the mod, as a plain switch. */
#ifndef FM_FEATURES_H
#define FM_FEATURES_H

#include "fm_event.h"

#define FM_FEATURE(label) static int feature_hidden
#define FM_FEATURE_HIDDEN() feature_hidden
FM_NOTICE_EVENT(FM_FeaturesChanged, FM_EVENT_TASK, "none", 0, 0);

#endif
