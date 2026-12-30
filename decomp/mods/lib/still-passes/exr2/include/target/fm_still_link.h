#ifndef FM_STILL_LINK_H
#define FM_STILL_LINK_H

#include "fm_still_compile.h"

#include <stdint.h>

/* An image without lib/features hides nothing. */
int fm_feature_hidden(unsigned int key) __attribute__((weak));
#define FM_STILL_OWNER_HIDDEN fm_feature_hidden

/* The ARM32 linker keeps these records from the selected objects and sorts
 * them by the numeric order in the section name (decomp/tools/mod.py). */
struct FM_StillFeature;
typedef struct {
    const struct FM_StillFeature *feature;
    uint32_t order;
} FM_StillLink;

#if __SIZEOF_POINTER__ == 4
_Static_assert(sizeof(FM_StillLink) == 8, "the ARM32 linker checks the record size");
#endif

#define FM_STILL_ORDER_NAME_(value) #value
#define FM_STILL_ORDER_NAME(value) FM_STILL_ORDER_NAME_(value)
#define FM_STILL_PASS_LINK(name, key) \
    static const FM_StillLink fm_still_link_##name \
        __attribute__((used, aligned(4), section("fm_still_pass_" FM_STILL_ORDER_NAME(key)))) = { \
            &fm_still_feature_##name, (key), \
        }

#define FM_STILL_BURST_EFFECTS 1

/* FM_StillFeature.storage of the CLARITY pass. */
#define FM_STILL_CLARITY_STORAGE 0u

#endif
