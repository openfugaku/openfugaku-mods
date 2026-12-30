/* Saved targets are lens-independent millimeters, with the native infinity
 * scalar. Lens calibration is consulted only when aiming or capturing. */
#include "../../include/fm_focus_preset.h"
#include "fm_focus_scale_units.h"

int FM_FocusPreset_distanceToTarget(double meters, int *target)
{
    unsigned int scalar;
    if (!target || !FM_FocusScale_metersToScalar(meters, &scalar)) return -22;
    *target = (int)scalar;
    return 0;
}

int FM_FocusPreset_targetToDistance(int target, double *meters)
{
    if (target <= 0 || !FM_FocusScale_scalarToMeters((unsigned int)target, meters))
        return -22;
    return 0;
}
