#ifndef FM_FOCUS_XPP_TARGET_CACHE_H
#define FM_FOCUS_XPP_TARGET_CACHE_H
#include "readback_hooks.h"
/* UI-task REC consumer. Returns1 with a current accepted frame and its fully
 * checked window. Returns0 without output publication while no sample exists,
 * validation is pending/refused, or posting failed. Each UI callback checks
 * at most32 reference values in both directions; no timer drives this job.
 * Calibration epochs/iris/context restart it, position serials/direction do
 * not. The caller still rechecks compatibility before using a conversion.
 * This checks conversion bounds, not physical optics or full lens lifecycle. */
struct FM_FocusXppTargetSample {
    struct FM_FocusXppFrameSample lens;
    struct FM_FocusXppReferenceWindow window;
};
/* Any ThreadX thread, not an ISR: in REC, post a UI preparation notification.
 * No conversion/cache work runs on the producer. Returns the shared post result;
 * a full/refused queue leaves no private latch. A later reply or consumer can
 * retry. Notifications are bounded by the existing 16-slot queue; their UI
 * callbacks use the existing coalesced window validator. Outside REC: -1. */
int FM_FocusXpp_targetPrepare(void);
int FM_FocusXpp_targetSnapshot(struct FM_FocusXppTargetSample *sample);
#endif
