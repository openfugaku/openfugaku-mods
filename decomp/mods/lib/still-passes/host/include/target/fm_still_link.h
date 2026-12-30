#ifndef FM_STILL_LINK_H
#define FM_STILL_LINK_H

#include "fm_still_compile.h"

#define FM_STILL_OWNER_HIDDEN NULL

/* A host test enrolls the declarations it wants: FM_StillEnroll(chain, FM_STILL_DECLARED(name)). */
#define FM_STILL_DECLARED(name) (&fm_still_feature_##name)
#define FM_STILL_PASS_LINK(name, key) \
    _Static_assert((key) != 0, "a pass has an order")

#define FM_STILL_BURST_EFFECTS 0

/* FM_StillFeature.storage of the CLARITY pass. */
#define FM_STILL_CLARITY_STORAGE 0u

#endif
