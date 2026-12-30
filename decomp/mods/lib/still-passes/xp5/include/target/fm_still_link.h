#ifndef FM_STILL_LINK_H
#define FM_STILL_LINK_H

#include "fm_still_compile.h"

int fm_feature_hidden(unsigned int key);
#define FM_STILL_OWNER_HIDDEN fm_feature_hidden

#include "fm_still_capture_chain.h"

/* The provider asks for its passes under its capture lock, before the first
 * qualified picture: preloaded images dispatch no boot subscribers. */
#define FM_STILL_PASS_LINK(name, key) \
    static void fm_still_enroll_##name(const struct FM_StillXP5RegisterPasses *event) \
    { FM_StillEnroll(event->chain, &fm_still_feature_##name); } \
    FM_ON(FM_StillXP5RegisterPasses, fm_still_enroll_##name)

#define FM_STILL_BURST_EFFECTS 0

/* FM_StillFeature.storage of the CLARITY pass. */
#define FM_STILL_CLARITY_STORAGE 0u

#endif
