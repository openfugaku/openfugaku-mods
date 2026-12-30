/* Read-only X-Processor 4 optics for the hyperfocal distance: the focal
 * length stock keeps for the lens (two bytes, low first, tenths of a
 * millimeter) and the F-number stock shows (100 x N). Both are stock symbol
 * names of the target. */
#include "fm_hyperfocal_xp4.h"

extern const volatile unsigned char lens_focal_length_tenths[2];
extern const volatile unsigned short record_f_number_100;

static void read_once(struct FM_hyperfocal_optics *optics)
{
    optics->focal_tenths = (unsigned int)lens_focal_length_tenths[0] |
                           (unsigned int)lens_focal_length_tenths[1] << 8;
    optics->f_number_100 = record_f_number_100;
}

int FM_hyperfocalReadOptics(struct FM_hyperfocal_optics *optics)
{
    struct FM_hyperfocal_optics again;

    if (!optics) return 0;
    read_once(optics);
    read_once(&again);
    return FM_hyperfocalSameOptics(optics, &again);
}

int FM_hyperfocalOpticsValid(const struct FM_hyperfocal_optics *optics)
{
    return optics && optics->focal_tenths && optics->focal_tenths < 65535u &&
           optics->f_number_100 && optics->f_number_100 < 65535u;
}

int FM_hyperfocalSameOptics(const struct FM_hyperfocal_optics *a,
                            const struct FM_hyperfocal_optics *b)
{
    return a->focal_tenths == b->focal_tenths && a->f_number_100 == b->f_number_100;
}
