#include "telemetry.h"
#include "api.h"
#include "x70mod.h"
#include "graphics/openvg/core/vgc_commands.h"

/* Opt-in X70 1.10 only. At each of the three verified final launch writes,
 * sample immediately before the stock store. Count status observations
 * separately. They need not be one-to-one with launches. */
#ifdef FM_GPU_CALIBRATION
#include "fm_gpu_calibration.h"
#include "x70_timer_clock.h"

unsigned int FM_GPU_clock(void)
{
    struct timer_clock_sample reading;
    if (!x70_timer_clock_read(&reading)) return reading.timestamp;
    if (FM_GPU_active) FM_GPU_active->fault = 1;
    return 0;
}

static void calibration_launch(int index, unsigned int value)
{
    FM_GPU_launch(index);
    graphics_write_register_word(index, value);
}
/* X70 1.10 BL sites 0xbce01c, 0xbcdfc8 and 0xbce31c. */
FM_HOOK_CALL(graphics_set_command_bases, graphics_write_register_word, 3, calibration_launch);
FM_HOOK_CALL(graphics_set_execution_command, graphics_write_register_word, 10, calibration_launch);
FM_HOOK_CALL(graphics_dispatch_completed_command, graphics_write_register_word, 4, calibration_launch);
#endif

static unsigned int pending_bytes(struct vgc_command_context *commands)
{
    unsigned int bytes = vgc_pending_command_bytes(commands);
    if (bytes) Focalized_telemetryCommandWords(bytes / 4u);
#ifdef FM_GPU_CALIBRATION
    FM_GPU_commands(bytes / 4u);
#endif
    return bytes;
}
/* The second read includes the end marker and precedes cursor retirement.
 * Count every resource submission, including automatic mid-draw flushes. */
FM_HOOK_CALL(gles_queue_pending_resource, vgc_pending_command_bytes, 2, pending_bytes);
