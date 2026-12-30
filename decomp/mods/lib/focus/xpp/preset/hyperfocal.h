#ifndef FM_FOCUS_XPP_HYPERFOCAL_H
#define FM_FOCUS_XPP_HYPERFOCAL_H

#include "readback_hooks.h"
#include "fm_hyperfocal_xpp.h"

/* A stable, read-only snapshot of the optical inputs used for one finite
 * hyperfocal target. Frame position, direction and refresh serial are carried
 * for the caller's request guard; compatibility is the lifecycle epoch,
 * normalized iris and native reference context. */
struct FM_FocusXppHyperfocalSample {
    struct FM_FocusXppFrameSample frame;
    struct FM_hyperfocal_optics optics;
    int coc_um;
    unsigned int target;
};

/* Return 1 and publish a complete snapshot, or 0 without changing sample.
 * The snapshot requires live REC mode, an available aperture/lens link, known
 * positive optical inputs and a representable finite result. */
int FM_FocusXpp_hyperfocalSnapshot(struct FM_FocusXppHyperfocalSample *sample);

/* Re-read and compare compatible optical state. Physical position, direction
 * and refresh serial may change; calibration/lens state and target inputs may
 * not. */
int FM_FocusXpp_hyperfocalMatches(const struct FM_FocusXppHyperfocalSample *sample);

#endif
