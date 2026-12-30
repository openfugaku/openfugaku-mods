#ifndef FM_FOCUS_XPP_REQUEST_H
#define FM_FOCUS_XPP_REQUEST_H
#include "readback_hooks.h"
struct FM_FocusXppHyperfocalSample;
/* REC UI-task caller only. The expected accepted frame includes physical
 * start, calibration epoch, direction, normalized iris and native context.
 * A refresh with identical values may advance serial without refusing the
 * request. Recheck the frame after stock permission before target publication.
 * Caller supplies a qualified reference/bounds. Optional optical geometry
 * must still match the live snapshot both before and after native permission,
 * and use the expected sample's calibration epoch, iris and native context.
 * Its position, direction and serial may differ from the request frame.
 * Return1 publishes dispatch result; return0 leaves result and absolute target
 * untouched. Stock permission may clear its own relative amount on refusal. */
int FM_FocusXpp_submitReference(const struct FM_FocusXppFrameSample *expected,
    int reference, const struct FM_FocusXppHyperfocalSample *geometry, int *result);
#endif
