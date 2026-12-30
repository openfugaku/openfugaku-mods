/* X-Processor 4 optics for the hyperfocal distance (lib/hyperfocal). */
#ifndef FM_HYPERFOCAL_XP4_H
#define FM_HYPERFOCAL_XP4_H

#include "fm_hyperfocal.h"

/* One read of the lens focal length (tenths of a millimeter) and the F-number
 * the shooting display shows (100 x N), from stock's own words. */
struct FM_hyperfocal_optics {
    unsigned int focal_tenths, f_number_100;
};

/* Return 1 after two reads in a row that agree, or 0: the values are then no
 * mix of before and after a change. */
int FM_hyperfocalReadOptics(struct FM_hyperfocal_optics *optics);

/* A known focal length and F-number: both are 0 until a lens with contacts
 * has reported them. */
int FM_hyperfocalOpticsValid(const struct FM_hyperfocal_optics *optics);

int FM_hyperfocalSameOptics(const struct FM_hyperfocal_optics *a,
                            const struct FM_hyperfocal_optics *b);

#endif
