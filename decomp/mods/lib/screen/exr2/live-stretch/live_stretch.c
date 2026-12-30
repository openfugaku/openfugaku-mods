/* EXR II scales the live view for the panel or HDMI from one scale state, set where stock
 * applies its display buffers. */
#include "../../include/target/fm_screen_live_stretch_provider.h"
#include "fm_hook.h"
#include "api.h"
#include "fm_camera_state.h"
#include "drivers/display/output_configuration_state.h"
#include "drivers/display/display_input_state.h"
#include "capture/record/display_buffer_state.h"
#include <stddef.h>

int display_apply_scale_layout(const struct DisplayScaleState *input);
int display_write_scale_registers(int engine, const struct DisplayScaleRegisters *configuration);
unsigned int __aeabi_uidiv(unsigned int numerator, unsigned int denominator);

typedef char scale_control_layout[
    offsetof(struct s53c_display_buffer_state, primary_x) +
    offsetof(struct DisplayScaleState, control) ==
    offsetof(struct s53c_display_buffer_state, flip) ? 1 : -1];
typedef char scale_flag_layout[
    offsetof(struct s53c_display_buffer_state, primary_x) +
    offsetof(struct DisplayScaleState, flag) ==
    offsetof(struct s53c_display_buffer_state, primary_parameter) ? 1 : -1];

/* One axis of the scaler: `source` samples from `position` become `target`
 * output samples, centered in `output` of them. The step is 4.12. The phase
 * is what the last output sample leaves of the last source sample, in 1/128.
 * An unscaled axis is placed by its output origin, a scaled one by its
 * source origin. */
static void center_axis(struct DisplayScaleRegisters *scaler, int axis, unsigned int position,
                        unsigned int source, unsigned int target, unsigned int output)
{
    /* Enlarging spans the samples' centers, one fewer than their count. */
    const unsigned int span = source < target ? source - 1 : source;
    const unsigned int step = (unsigned short)__aeabi_uidiv(span * 4096, target);
    const unsigned int margin = (output - target) / 2;
    const int scaled = step != 4096;

    scaler->size[axis] = source;
    scaler->increments[axis] = step;
    scaler->phases[axis] = scaled ? (((source - 1) * 4096 - (target - 1) * step) >> 5) & 255 : 0;
    scaler->origin[axis] = scaled ? margin : position + margin;
    scaler->source_origin[axis] = scaled ? position : 0;
}

/* The stock call starts a scaled image at output row and column zero; this
 * writes its registers again with the reduced image centered. */
static int center_live_view_scale(const struct DisplayScaleState *input,
                                  unsigned int output_width,
                                  unsigned int output_height, int engine)
{
    struct DisplayScaleRegisters scaler = {0};

    center_axis(&scaler, 0, input->x, input->width, input->target_width, output_width);
    center_axis(&scaler, 1, input->y, input->height, input->target_height, output_height);
    scaler.width_limit = input->option;
    scaler.control = input->control;
    scaler.flag = input->flag;
    return display_write_scale_registers(engine, &scaler);
}

/* Apply the same linear desqueeze to the internal REC LCD or HDMI bridge
 * route. The latter selects engine 0; the rear LCD route selects engine 1. */
int FM_Screen_applyStretchedScale(const struct DisplayScaleState *stock)
{
    struct DisplayScaleState squeezed;
    unsigned int ratio = FM_Screen_liveStretch(), target_width, target_height;
    unsigned int numerator, denominator;
    int engine, lcd_route, hdmi_route;
    int status;
    lcd_route = display_configuration_selection.bridge_mode == 0 &&
        display_configuration_selection.primary_source == 0;
    hdmi_route = display_configuration_selection.bridge_mode == 1;
    if (ratio <= 100 || FM_CameraState_mode() != FM_CAMERA_STATE_REC ||
        (!lcd_route && !hdmi_route) || !stock->width || !stock->height ||
        !stock->target_width || !stock->target_height)
        return display_apply_scale_layout(stock);
    /* Keep the corrected source aspect ratio and fit the result within the
     * selected output rectangle. This yields vertical bars for the usual
     * 1.33x+ desqueeze, including 720p/1080p HDMI, while also handling a
     * custom ratio whose corrected aspect is narrower than the output. */
    if ((unsigned int)stock->width * ratio * stock->target_height >=
        (unsigned int)stock->height * 100 * stock->target_width) {
        target_width = stock->target_width;
        numerator = (unsigned int)stock->target_width * stock->height * 100;
        denominator = (unsigned int)stock->width * ratio;
        target_height = (numerator + denominator / 2) / denominator;
    } else {
        target_height = stock->target_height;
        numerator = (unsigned int)stock->target_height * stock->width * ratio;
        denominator = (unsigned int)stock->height * 100;
        target_width = (numerator + denominator / 2) / denominator;
    }
    if (!target_width || !target_height ||
        target_width > stock->target_width || target_height > stock->target_height)
        return display_apply_scale_layout(stock);
    squeezed = *stock;
    squeezed.target_width = (unsigned short)target_width;
    squeezed.target_height = (unsigned short)target_height;
    status = display_apply_scale_layout(&squeezed);
    if (status != 0) return status;
    engine = display_configuration_selection.bridge_mode == 0 &&
        (unsigned int)display_configuration_selection.primary_source <= 1 ?
        1 - display_configuration_selection.primary_source : 0;
    return center_live_view_scale(&squeezed, stock->target_width,
                                  stock->target_height, engine);
}
FM_HOOK_CALL(s53c_apply_display_buffers, display_apply_scale_layout, 1,
              FM_Screen_applyStretchedScale);
