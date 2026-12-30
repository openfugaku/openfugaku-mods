/* The half-press's phase measurement and the decision made from it. */
#include "api.h"
#include "x70_af_inputs.h"
#include "x70_af_stock.h"
#include "af_math.h"
#include "fm_event.h"
#include "../../include/fm_focus_af.h"

void FM_FocusAf_measurement(struct FM_FocusAfMeasurement *m)
{
    m->count = s54_s1_hybrid_state.pdaf_sample_count;
    m->quality = s54_s1_hybrid_state.pdaf_result_quality;
    m->outcome = s54_s1_hybrid_state.hybrid_outcome;
    m->position = s54_s1_hybrid_state.measurement_command_target_pulses;
    m->frame = s54_s1_hybrid_state.measurement_command_direction;
    m->drive_target = s54_s1_hybrid_state.drive_target_pulses;
    m->target = s54_s1_hybrid_state.pdaf_returned_target_pulses;
    m->target_frame = s54_s1_hybrid_state.lens_coordinate_mode;
    /* Central single area: classes 0/6 take the returned PD target directly. */
    m->target_is_direct = s54_s1_hybrid_state.pdaf_area_class == 0 ||
                          s54_s1_hybrid_state.pdaf_area_class == 6;
    /* Hybrid +0xd2/+0xd0, written per press by
     * s54_initialize_s1_pdaf_limits_and_tolerances from the lens limit query,
     * so the macro/normal range is already in them. */
    m->far_limit = s54_s1_hybrid_state.lower_focus_limit_pulses;
    m->near_limit = s54_s1_hybrid_state.upper_focus_limit_pulses;
    m->has_lines = s54_s1_hybrid_state.paf_work != 0;
}

int FM_FocusAf_lines(int index, int group, struct af_math_pd_line lines[FM_FOCUS_AF_LINES])
{
    /* Stock has already converted every line to signed 16.16 defocus at +90
     * using its lens-dependent calibration. The lines are the recorded
     * PafCorrelationWork, not raw PD pixels. */
    const union af_stock_pd_work *work =
        &s54_s1_hybrid_state.paf_work->banks[index].areas[0].groups[group].work;
    int line;
    if (work->curve_samples != 41) return 0;
    for (line = 0; line < FM_FOCUS_AF_LINES; ++line) {
        lines[line].flags = work->lines[line].flags;
        lines[line].shift_8_8 = work->lines[line].shift_8_8;
        lines[line].defocus_16_16 = work->lines[line].defocus_16_16;
    }
    return 1;
}

/* Frame 1 is the frame of stock's limits. */
int FM_FocusAf_toLimitFrame(int position, int frame)
{
    return configuration_adjust_direction_word(position, frame, 1);
}

void FM_FocusAf_setDriveTarget(int target)
{
    s54_s1_hybrid_state.drive_target_pulses = target;
}

void FM_FocusAf_setDrive(int target, int frame)
{
    s54_s1_hybrid_state.drive_target_pulses = target;
    s54_s1_hybrid_state.drive_approach_direction = frame;
}

/* Outcome 0 performs the stock drive and a new PD measurement. */
void FM_FocusAf_driveAndMeasure(int target, int frame)
{
    s54_s1_hybrid_state.hybrid_outcome = FM_FOCUS_AF_MEASURE_AGAIN;
    FM_FocusAf_setDrive(target, frame);
}

void FM_FocusAf_meter(struct FM_FocusAfMeter *meter)
{
    struct x70_af_meter m;
    x70_af_meter_read(&m, x70_af_gate_policy);
    meter->brightness = m.brightness; meter->threshold = m.threshold;
    meter->margin = m.margin; meter->aperture_bin = m.aperture_bin;
    meter->gate_key = m.gate_key; meter->factory_gate = m.factory_gate;
    meter->baseline = m.baseline; meter->resource = m.resource;
    meter->bucket = m.bucket; meter->area_class = m.area_class;
    meter->item = m.item; meter->mode = m.mode;
}
