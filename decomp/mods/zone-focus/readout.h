/* What the readout says about a depth of field: its text and the bar's scale. */
#ifndef ZONE_FOCUS_READOUT_H
#define ZONE_FOCUS_READOUT_H

#include "fm_depth_of_field.h"

#define ZONE_COC_STANDARD_UM 20u        /* APS-C */
#define ZONE_COC_STRICT_UM 15u
#define ZONE_TEXT 40                    /* readout buffer size */

/* The circle of confusion of a picture enlarged after / before times by a
 * digital crop, at least 1. */
unsigned int zone_enlarged_coc_um(unsigned int coc_um, unsigned int before, unsigned int after);

/* 1 when the focus is within 6% of the hyperfocal distance. */
int zone_at_hyperfocal(const struct FM_DepthOfField *zone);

/* "0.45m", "1.5m", "12m", "4.9ft", "33ft" or "~" (infinity); returns the length. */
unsigned int zone_format_distance(char *out, unsigned int mm, int feet);
/* "1.5m > 1.1m - 2.4m", "H 2.2m > 1.1m - ~", or "~ HYPERFOCAL 2.2m" at infinity. */
unsigned int zone_format_readout(char *out, const struct FM_DepthOfField *zone, int feet);

#define ZONE_SCALE_NEAR_MM 300u
#define ZONE_SCALE_FAR_MM 30000u
/* Horizontal position 0..width of a distance on the bar: logarithmic from
 * 0.3 m to 30 m, infinity at the right end. */
unsigned int zone_scale_x(unsigned int mm, unsigned int width);

#endif
