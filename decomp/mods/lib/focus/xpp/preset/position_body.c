/* X-T20 physical-frame adapter. Saved targets remain lens-independent mm;
 * movement uses the stock absolute-reference path, never a raw counter delta. */
#include "x70mod.h"
#include "../../include/fm_focus_preset.h"
#include "target_cache.h"
#include "fm_focus_scale.h"
#include "request.h"
#include "hyperfocal.h"

extern volatile unsigned char ui_mode;
extern unsigned int dispatch_current_task(void);

X70_SHARED int snap_target = 1000;
X70_SHARED int snap_tolerance; /* exact native position equality until calibrated */
X70_SHARED int snap_min_position = -32767, snap_max_position = 32767;
X70_SHARED int snap_overshoot, snap_approach = 1, snap_reversal_offset;
X70_SHARED unsigned int snap_hyperfocal, snap_hyperfocal_once;
X70_SHARED int snap_coc_um = 20;

int FM_FocusPreset_available(void) { return 1; }
int FM_FocusPreset_tracksPosition(void) { return 1; }
int FM_FocusPreset_request(int target) { (void)target; return 0; }
int FM_FocusPreset_hasHyperfocal(void) { return 1; }

/* Only the UI task writes this operation frame. A new position read replaces
 * it; status/gesture context reads never change its coordinate system. */
static struct {
    struct FM_FocusXppTargetSample sample;
    struct FM_FocusXppReferenceTarget aim;
    struct FM_FocusXppHyperfocalSample geometry;
    int minimum, maximum, valid, aimed, hyperfocal;
} pose;

static int pose_ui(void) { return ui_mode == 3 && dispatch_current_task() == 1; }
static int hyperfocal_selected(void)
{
    return __atomic_load_n(&snap_hyperfocal, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&snap_hyperfocal_once, __ATOMIC_ACQUIRE);
}
static int geometry_matches(void)
{
    return !pose.aimed || (pose.hyperfocal == hyperfocal_selected() &&
        (!pose.hyperfocal || FM_FocusXpp_hyperfocalMatches(&pose.geometry)));
}
static int calibration_matches(const struct FM_FocusXppFrameSample *a,
                               const struct FM_FocusXppFrameSample *b)
{
    return a->context == b->context && a->frame.iris == b->frame.iris &&
        a->frame.context == b->frame.context;
}
static int frame_matches(const struct FM_FocusXppFrameSample *expected)
{
    struct FM_FocusXppFrameSample current;
    return pose_ui() && FM_FocusXpp_frameSnapshot(&current) &&
        calibration_matches(expected, &current) &&
        expected->frame.position == current.frame.position &&
        expected->frame.direction == current.frame.direction;
}

unsigned int FM_FocusPreset_context(void)
{
    struct FM_FocusXppFrameSample sample;
    return pose_ui() && FM_FocusXpp_frameSnapshot(&sample) ? sample.context : 0;
}

unsigned int FM_FocusPreset_pressContext(void)
{
    return pose_ui() ? FM_FocusXpp_gestureContext() : 0;
}

int FM_FocusPreset_position(void)
{
    struct FM_FocusXppTargetSample sample;
    struct FM_FocusXppReferenceTarget minimum, maximum;
    if (!pose_ui()) return -32768;
    pose.valid = pose.aimed = pose.hyperfocal = 0;
    if (!FM_FocusXpp_targetSnapshot(&sample) ||
        !FM_FocusXpp_aimReference(&sample.lens.frame, &sample.window,
            sample.window.minimum, &minimum) ||
        !FM_FocusXpp_aimReference(&sample.lens.frame, &sample.window,
            sample.window.maximum, &maximum) ||
        minimum.position > maximum.position || !frame_matches(&sample.lens)) return -32768;
    pose.sample = sample;
    pose.minimum = minimum.position;
    pose.maximum = maximum.position;
    pose.valid = 1;
    return sample.lens.frame.position;
}

unsigned int FM_FocusPreset_measuredDirection(void)
{
    return pose_ui() && pose.valid ? pose.sample.lens.frame.direction : 2;
}

int FM_FocusPreset_positionMatches(int position)
{
    return pose_ui() && pose.valid && position == pose.sample.lens.frame.position &&
        frame_matches(&pose.sample.lens) && geometry_matches();
}

int FM_FocusPreset_rawPosition(void)
{
    struct FM_FocusXppFrameSample sample;
    return pose_ui() && FM_FocusXpp_frameSnapshot(&sample) ? sample.frame.position : -32768;
}
unsigned int FM_FocusPreset_direction(void)
{
    struct FM_FocusXppFrameSample sample;
    return pose_ui() && FM_FocusXpp_frameSnapshot(&sample) ? sample.frame.direction : 2;
}
int FM_FocusPreset_moving(void)
{
    struct FM_FocusXppFrameSample sample;
    return !pose_ui() || !FM_FocusXpp_frameSnapshot(&sample);
}

int FM_FocusPreset_aim(int target)
{
    struct FM_FocusXppReferenceTarget aim;
    struct FM_FocusXppHyperfocalSample geometry;
    int reference, hyperfocal;
    if (!pose_ui()) return -32768;
    pose.aimed = pose.hyperfocal = 0;
    hyperfocal = hyperfocal_selected();
    if (!pose.valid || target <= 0 ||
        (hyperfocal && (!FM_FocusXpp_hyperfocalSnapshot(&geometry) ||
            geometry.target != (unsigned int)target ||
            !calibration_matches(&pose.sample.lens, &geometry.frame))) ||
        !FM_FocusScale_scalarToReference((unsigned int)target, &reference) ||
        !FM_FocusXpp_aimReference(&pose.sample.lens.frame, &pose.sample.window, reference, &aim) ||
        !frame_matches(&pose.sample.lens) || hyperfocal != hyperfocal_selected() ||
        (hyperfocal && !FM_FocusXpp_hyperfocalMatches(&geometry))) {
        pose.valid = 0;
        return -32768;
    }
    pose.aim = aim;
    if (hyperfocal) pose.geometry = geometry;
    pose.hyperfocal = hyperfocal;
    pose.aimed = 1;
    return aim.position;
}

int snap_bound_position(int position)
{
    if (!pose_ui() || !pose.valid) return -32768;
    if (position < pose.minimum) return pose.minimum;
    return position > pose.maximum ? pose.maximum : position;
}

int FM_FocusPreset_savedTarget(int position, unsigned int direction, int *target)
{
    struct FM_FocusXppTargetSample before, after;
    struct FM_FocusXppReferenceFrame captured;
    unsigned int scalar;
    int reference;
    if (!target || !pose_ui() || direction > 1 ||
        !FM_FocusXpp_targetSnapshot(&before)) return 0;
    captured = before.lens.frame;
    /* The shared engine supplies the position/direction BEFORE the first
     * snap. The compatible epoch retains its iris/context; current position
     * and direction may legitimately differ after that move. */
    captured.position = position;
    captured.direction = direction;
    if (!FM_FocusXpp_captureReference(&captured, &before.window, &reference) ||
        !FM_FocusScale_referenceToScalar(reference, &scalar) ||
        !FM_FocusXpp_targetSnapshot(&after) || !pose_ui() ||
        !calibration_matches(&before.lens, &after.lens) ||
        before.window.minimum != after.window.minimum ||
        before.window.maximum != after.window.maximum) return 0;
    *target = (int)scalar;
    return 1;
}

int FM_FocusPreset_move(int start, int destination, unsigned int state, int *result)
{
    struct FM_FocusXppReferenceFrame frame;
    struct FM_FocusXppReferenceTarget target;
    int reference;
    (void)state; /* Native permission checks the live UI state before writing. */
    if (!result || !pose.aimed || !FM_FocusPreset_positionMatches(start) ||
        destination < pose.minimum || destination > pose.maximum) return 0;
    if (pose.aimed && destination == pose.aim.position) reference = pose.aim.reference;
    else {
        frame = pose.sample.lens.frame;
        frame.position = destination;
        if (!FM_FocusXpp_captureReference(&frame, &pose.sample.window, &reference) ||
            !FM_FocusXpp_aimReference(&pose.sample.lens.frame, &pose.sample.window,
                reference, &target) || target.position != destination) return 0;
    }
    if (!FM_FocusPreset_positionMatches(start)) return 0;
    return FM_FocusXpp_submitReference(&pose.sample.lens, reference,
        pose.aimed && pose.hyperfocal ? &pose.geometry : 0, result);
}
