/* X-T20 (X-Processor Pro) optics for the hyperfocal distance (lib/hyperfocal). */
#ifndef FM_HYPERFOCAL_XPP_H
#define FM_HYPERFOCAL_XPP_H

#include "fm_hyperfocal.h"

/* One read of the displayed aperture, the lens focal length and the lens
 * link state, with the runtime objects they came from. */
struct FM_hyperfocal_optics {
    const volatile unsigned int *record;
    const volatile unsigned char *lens_snapshot;
    unsigned int focal_tenths, f_number_100;
    unsigned int aperture_blocked, snapshot_lens_execution;
    unsigned int live_lens_execution;
    unsigned char lens_errors[4];
};

/* Return 1 after a read in REC whose source objects stayed in place, or 0. */
int FM_hyperfocalReadOptics(struct FM_hyperfocal_optics *optics);

/* A known focal length and F-number with the lens attached and error free. */
int FM_hyperfocalOpticsValid(const struct FM_hyperfocal_optics *optics);

int FM_hyperfocalSameOptics(const struct FM_hyperfocal_optics *a,
                            const struct FM_hyperfocal_optics *b);

#endif
