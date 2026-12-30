/* Fallback target 2 and the AF MISS row park at the hyperfocal pulses (range.c).
 * Missing-target fallback answers with a pose; the body drives there itself. */
#include "af.h"
#include "fm_focus_af.h"
#include "fm_focus_miss.h"

FM_NATIVE_SETTINGS_SHARED struct {
    int active, item, failed, pre_valid;
    int pre_position, pre_frame;
    int good_valid, good_position, good_frame;
    int selected_valid, selected_position, selected_frame;
    unsigned int begins, failures, locks;
} af_fallback;

static int valid_pose(int position, int frame)
{
    return position != FM_FOCUS_NO_POSITION && frame >= 0 && frame < FM_FOCUS_FRAMES;
}

static void press_starting(const struct FM_FocusPressStarting *press)
{
    af_range_press_begin();
    if (af_fallback_on()) {
        int position = (short)FM_FocusMiss_position();
        int frame = FM_FocusMiss_frame();
        af_fallback.active = 1;
        af_fallback.item = press->item;
        af_fallback.failed = 0;
        af_fallback.selected_valid = 0;
        af_fallback.pre_position = position;
        af_fallback.pre_frame = frame;
        af_fallback.pre_valid = valid_pose(position, frame);
        ++af_fallback.begins;
    }
}
FM_ON(FM_FocusPressStarting, press_starting);

static void missed(const struct FM_FocusMissed *miss)
{
    if (af_fallback_on() && af_fallback.active) {
        int position = af_fallback.pre_position;
        int frame = af_fallback.pre_frame;
        int valid = af_fallback.pre_valid;
        af_fallback.failed = 1;
        ++af_fallback.failures;
        if (af_effective.fallback_target == 1 && af_fallback.good_valid) {
            position = af_fallback.good_position;
            frame = af_fallback.good_frame;
            valid = 1;
        }
        if ((af_menu.miss && !af_capture_held) || af_effective.fallback_target == 2) {
            int bounded;
            struct FM_FocusAfMeasurement m;
            int hyper = af_miss_hyperfocal_pulses();
            int hframe = FM_FocusMiss_frame();
            FM_FocusAf_measurement(&m);
            if (af_bound_s1_target(hyper, m.frame, &bounded) != AF_TARGET_REJECTED &&
                valid_pose(bounded, hframe)) {
                position = bounded;
                frame = hframe;
                valid = 1;
                ++af_range_log.parks;
            }
        }
        if (valid) {
            af_fallback.selected_position = position;
            af_fallback.selected_frame = frame;
            af_fallback.selected_valid = 1;
            *miss->position = position;
            *miss->frame = frame;
            *miss->answered = 1;
        }
    }
}
FM_ON(FM_FocusMissed, missed);

static void miss_reported(const struct FM_FocusMissReported *miss)
{
    if (af_fallback_on() && af_fallback.active &&
        af_fallback.failed && af_fallback.selected_valid) {
        *miss->position = af_fallback.selected_position;
        *miss->answered = 1;
    }
}
FM_ON(FM_FocusMissReported, miss_reported);

static void press_ending(const struct FM_FocusPressEnding *press)
{
    if (af_fallback_on() && af_fallback.active) {
        if (!af_fallback.failed && af_fallback.item == press->item &&
            press->arrived && FM_FocusMiss_found(af_fallback.item)) {
            int position = (short)FM_FocusMiss_position();
            int frame = FM_FocusMiss_frame();
            if (valid_pose(position, frame)) {
                af_fallback.good_position = position;
                af_fallback.good_frame = frame;
                af_fallback.good_valid = 1;
                ++af_fallback.locks;
            }
        }
        af_fallback.active = 0;
    }
}
FM_ON(FM_FocusPressEnding, press_ending);
