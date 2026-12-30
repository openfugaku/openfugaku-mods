/* X70's fixed 18.5 mm lens model for persisted Snap distances. This calibration
 * belongs to the X70 body, not the shared settings codec or XPP adapter. */
#include "snap_stock.h"
#include "../../include/fm_focus_preset.h"
#include "x70_json.h"

int FM_FocusPreset_distanceToTarget(double meters, int *target)
{
    double denominator, steps;
    int pulses = -119;
    if (meters) {
        denominator = 20000 * meters - 370;
        if (denominator <= 0) return -22;
        steps = 1827615 / denominator;
        if (steps > snap_max_position + 119.5) return -22;
        pulses = -119 + x70_json_to_int(steps + 0.5);
    }
    if (pulses < snap_min_position || pulses > snap_max_position) return -22;
    *target = pulses;
    return 0;
}

int FM_FocusPreset_targetToDistance(int target, double *meters)
{
    if (target < snap_min_position || target > snap_max_position) return -22;
    *meters = target <= -119 ? 0 : (185.0 + 1827615.0 / (2 * (target + 119))) / 10000.0;
    return 0;
}
