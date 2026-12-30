#ifndef FM_FOCUS_XPP_READBACK_HOOKS_H
#define FM_FOCUS_XPP_READBACK_HOOKS_H
#include "readback.h"
#include "reference.h"
/* A read-only UI consumer. */
int FM_FocusXpp_readbackSnapshot(struct FM_FocusReadbackSample *sample);
/* A gesture may retain this epoch during an in-flight query only when a prior
 * accepted sample in the same epoch exists and no invalidation was observed. */
unsigned int FM_FocusXpp_gestureContext(void);
/* Position and its conversion frame from the same accepted query. context is
 * the compatibility epoch; frame.context is the native conversion context.
 * Unknown direction refuses. No lens request or output write on refusal. */
struct FM_FocusXppFrameSample {
    unsigned int context, serial;
    struct FM_FocusXppReferenceFrame frame;
};
int FM_FocusXpp_frameSnapshot(struct FM_FocusXppFrameSample *sample);
#endif
