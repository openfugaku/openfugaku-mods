#ifndef FM_STILL_NEGATIVE_TABLES_H
#define FM_STILL_NEGATIVE_TABLES_H

#include "fm_film_negative.h"

/* Unpack the inversion's tables (sizeof *out, 21 KB). 0, or -22 when the packed
 * copy does not expand. */
int FM_StillBorderUnpackNegative(struct FM_Negative_tables *out);

#endif
