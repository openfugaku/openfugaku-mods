/* No preset distances: this body's lens model or MF request is not known. */
#include "../../include/fm_focus_preset.h"

int snap_target, snap_tolerance, snap_min_position, snap_max_position;
int snap_overshoot, snap_approach, snap_reversal_offset;
unsigned int snap_hyperfocal, snap_hyperfocal_once;
int snap_coc_um;

int FM_FocusPreset_available(void) { return 0; }
int FM_FocusPreset_request(int target) { (void)target; return 0; }
int FM_FocusPreset_hasHyperfocal(void) { return 0; }
int FM_FocusPreset_hyperfocalTarget(int *target) { (void)target; return 0; }
unsigned int FM_FocusPreset_uiMode(void) { return 0; }
int FM_FocusPreset_modeOk(void) { return 0; }
int FM_FocusPreset_distanceToTarget(double meters, int *target) { (void)meters; (void)target; return -22; }
int FM_FocusPreset_targetToDistance(int target, double *meters) { (void)target; (void)meters; return -22; }
int FM_FocusPreset_hasTargetText(void) { return 0; }
const char *FM_FocusPreset_targetText(int target, int hyperfocal, char *out)
{
    (void)target;
    (void)hyperfocal;
    (void)out;
    return 0;
}
