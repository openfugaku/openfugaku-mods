#include "request.h"
#include "hyperfocal.h"
#include "readback_hooks.h"

extern volatile unsigned char ui_mode;
extern unsigned int dispatch_current_task(void);
extern volatile short mf_absolute_reference_target;
extern int ui_update_record_release_eligibility(int policy);
extern void ui_request_record_focus_execution(unsigned int policy);
extern int ui_record_control_dispatch_candidate(void);

static int expected_sample(const struct FM_FocusXppFrameSample *expected)
{
    struct FM_FocusXppFrameSample sample;
    return FM_FocusXpp_frameSnapshot(&sample) &&
        sample.context == expected->context &&
        sample.frame.position == expected->frame.position &&
        sample.frame.direction == expected->frame.direction &&
        sample.frame.iris == expected->frame.iris &&
        sample.frame.context == expected->frame.context;
}

static int expected_geometry(const struct FM_FocusXppFrameSample *expected,
    const struct FM_FocusXppHyperfocalSample *geometry)
{
    /* Position, direction and serial may advance while geometry is sampled.
     * The optical receipt must still belong to this calibration and frame. */
    return FM_FocusXpp_hyperfocalMatches(geometry) &&
        geometry->frame.context == expected->context &&
        geometry->frame.frame.iris == expected->frame.iris &&
        geometry->frame.frame.context == expected->frame.context;
}

int FM_FocusXpp_submitReference(const struct FM_FocusXppFrameSample *expected,
    int reference, const struct FM_FocusXppHyperfocalSample *geometry, int *result)
{
    /* 30000 is the UI's native unset SNAPMF target, distinct from the lower
     * resolver's INT_MIN bypass. Neither may be installed as a mod target. */
    if (!result || !expected || !expected->context ||
        expected->frame.position <= -32768 || expected->frame.position > 32767 ||
        expected->frame.direction > 1 || reference <= -32768 || reference > 32767 ||
        reference == 30000 || ui_mode != 3 || dispatch_current_task() != 1) return 0;
    if ((geometry && !expected_geometry(expected, geometry)) ||
        !expected_sample(expected)) return 0;
    if (!ui_update_record_release_eligibility(0)) return 0;
    /* The permission path can call other firmware routines. Recheck the
     * expected frame and optional geometry before publishing an absolute
     * target write. Geometry matching also reads firmware state, so the
     * physical frame check must remain last. */
    if ((geometry && !expected_geometry(expected, geometry)) ||
        ui_mode != 3 || dispatch_current_task() != 1 || !expected_sample(expected)) return 0;
    mf_absolute_reference_target = (short)reference;
    ui_request_record_focus_execution(3);
    *result = ui_record_control_dispatch_candidate();
    return 1;
}
