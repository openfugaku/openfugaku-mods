#ifndef FM_STILL_LIGHT_MEMORY_H
#define FM_STILL_LIGHT_MEMORY_H

/* The cell planes lie in the shared effect arena's fixed slices, which other
 * passes' memory overlaps (xpp_still_cached.h, "Layout"). The tables are lent
 * for the run on the bodies whose arena is taken per run, and kept between
 * shots on the ones that hold it. */
#include "../xpp_shuffle.h"
#include "x70_halation.h"

void FM_StillLightLend(void *tables);
void FM_StillLightNextLook(const struct FM_XppNextLookDrawn *next);

#define FM_STILL_LIGHT_DISCS 0
#ifndef FM_HALATION_GLOW
#define FM_HALATION_GLOW 0      /* the target selects lib/halation's glow light */
#endif
#define FM_STILL_LIGHT_GLOW FM_HALATION_GLOW
#define FM_STILL_LIGHT_MEMORY \
    .storage = 4u /* XPP_STILL_ARENA */, .table_bytes = sizeof(struct x70_halo_tables), .lend_tables = FM_StillLightLend
#define FM_STILL_LIGHT_ALSO(name, feature, latched) FM_ON(FM_XppNextLookDrawn, FM_StillLightNextLook)

#endif
