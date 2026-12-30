#ifndef FM_STILL_LINK_H
#define FM_STILL_LINK_H

#include "fm_still_compile.h"

/* An image without lib/features hides nothing. */
int fm_feature_hidden(unsigned int key) __attribute__((weak));
#define FM_STILL_OWNER_HIDDEN fm_feature_hidden

#include "fm_event.h"
#include "../fm_xpp_still_looks.h"

/* The chain collects its passes at start-up, before the first still. */
struct FM_StillFeature;
void FM_XppStillRegister(const struct FM_StillFeature *);

#define FM_XPP_STILL_IS(look) || FM_XPP_STILL_ORDER == (look)
#define FM_STILL_PASS_LINK(name, key) \
    static __attribute__((unused)) void fm_still_place_##name(void) \
    { \
        enum { FM_XPP_STILL_ORDER = (key) }; \
        _Static_assert(0 FM_XPP_STILL_LOOKS(FM_XPP_STILL_IS), "this pass's order is not in FM_XPP_STILL_LOOKS"); \
    } \
    static void fm_still_enroll_##name(void) { FM_XppStillRegister(&fm_still_feature_##name); } \
    FM_ON(FM_BootSettings, fm_still_enroll_##name)

#define FM_STILL_BURST_EFFECTS 0

/* FM_StillFeature.storage of the CLARITY pass. */
#define FM_STILL_CLARITY_STORAGE 4u /* XPP_STILL_ARENA */

#endif
