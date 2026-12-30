/* Pure policy for AF Box Priority: where stock may pick up a subject. Host-testable in C. */
#ifndef FM_AF_BOX_PRIORITY_H
#define FM_AF_BOX_PRIORITY_H

#include <stdint.h>

/* Area modes of the X-Processor 5 AF box record. */
#define FM_AF_BOX_AREA_POINT_AFS 2u
#define FM_AF_BOX_AREA_ZONE_AFS 3u
#define FM_AF_BOX_AREA_POINT_AFC 6u
#define FM_AF_BOX_AREA_ZONE_AFC 7u

/* Search scales are tenths of the AF box; 255 searches the whole frame. */
#define FM_AF_BOX_SCALE_EXACT 10u

/* The search scale for one axis: the AF box itself in single point and zone AF while enabled,
 * otherwise stock's own scale. */
uint32_t FM_AfBoxPriority_searchScale(uint32_t enabled, uint32_t area_mode, uint32_t stock_scale);

#endif
