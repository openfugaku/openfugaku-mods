/* The stock resizer first describes its sensor sampling window. Rebuild the
 * streaming packet at a native-size destination before quality selection or
 * JPEG encoding; no full-size intermediate JPEG is produced. */
#include "api.h"
#include "x70mod.h"
#include "../../include/target/fm_crop_enlargement_provider.h"
#include "fm_hook.h"
#include "fm_still_run_events.h"
#include "ui/record/ui_input_settings.h"
#include "capture/frame/current_frame_processing_requests.h"

/* Last primary encoder packet, retained for capture diagnostics. */
X70_SHARED volatile unsigned int FM_teleconverter_output_width, FM_teleconverter_output_height;
X70_SHARED volatile unsigned int FM_teleconverter_output_scale_x, FM_teleconverter_output_scale_y,
    FM_teleconverter_output_shift;
static void observe_output(const struct current_resize_packet *packet)
{
    FM_teleconverter_output_width = packet->destination_width;
    FM_teleconverter_output_height = packet->destination_height;
    FM_teleconverter_output_scale_x = packet->scale_x;
    FM_teleconverter_output_scale_y = packet->scale_y;
    FM_teleconverter_output_shift = packet->shift;
}

/* Recover the covered source extent before Q12 rounding, as shaped-capture
 * does for crop coverage. The shift is the resizer's source decimation. */
static unsigned int native_extent(unsigned int destination, unsigned int scale, unsigned int shift)
{
    return ((((destination - 1) * scale + 4095) / 4096) + 1) << shift;
}

int FM_teleconverter_resize_planes(struct stage_state *stage, int enabled, int mode,
                                  const struct background_plane *source,
                                  const struct background_plane *destination,
                                  const struct background_plane *override,
                                  struct current_resize_packet *packet, int aspect_source)
{
    struct background_plane limited;
    unsigned int width, height, available_width, available_height;
    int result = record_current_resize_planes(stage, enabled, mode, source, destination,
                                              override, packet, aspect_source);
    if (result && packet && (mode == 1 || mode == 2)) observe_output(packet);
    /* mode 0 is the prescribed thumbnail/preview path. RAW-only has no
     * standalone JPEG; its preview retains the stock size too. */
    if (!result || !packet || (mode != 1 && mode != 2) ||
        FM_PictureShape_cropEnlarged() || ui_input_settings.ccd_raw == 1 ||
        !ui_input_settings.super_resolution_zoom ||
        ui_input_settings.super_resolution_zoom_step < 1 ||
        ui_input_settings.super_resolution_zoom_step > 2 ||
        packet->shift > 3 || packet->destination_width < 640 || packet->destination_height < 360 ||
        !packet->scale_x || !packet->scale_y) return result;
    available_width = native_extent(packet->destination_width, packet->scale_x, packet->shift);
    available_height = native_extent(packet->destination_height, packet->scale_y, packet->shift);
    width = packet->destination_width;
    height = packet->destination_height;
    if (width <= available_width && height <= available_height) return result;
    if (width > available_width) width = available_width;
    if (height > available_height) height = available_height;
    /* Streaming JPEG uses 16-pixel rows and eight-line blocks. Round down:
     * alignment must never introduce a new upsampling requirement. */
    width &= ~15u;
    height &= ~7u;
    if (width < 16 || height < 8) return result;
    limited = *destination;
    limited.line_size = width * 2;
    limited.stride = width * 2;
    limited.lines = height;
    result = record_current_resize_planes(stage, enabled, mode, source, &limited,
                                          override, packet, aspect_source);
    if (result) observe_output(packet);
    return result;
}
/* 0x0116d304, stock word 0xeb005011. Only the primary still encoder call. */
FM_HOOK_CALL(record_prepare_capture_compression, record_current_resize_planes, 1,
              FM_teleconverter_resize_planes);

/* Still passes ask before Resize whether the 35 or 50 mm crop they draw on is saved at its own size, as
 * FM_teleconverter_resize_planes will keep it, so a look sized in plane pixels is not shrunk for an
 * enlargement that never happens. */
static void saved_window(const struct FM_StillSavedWindowAsked *asked)
{
    if (!FM_PictureShape_cropEnlarged() && ui_input_settings.ccd_raw != 1 &&
        ui_input_settings.super_resolution_zoom && ui_input_settings.super_resolution_zoom_step >= 1 &&
        ui_input_settings.super_resolution_zoom_step <= 2)
        *asked->native_size = true;
}
FM_ON(FM_StillSavedWindowAsked, saved_window);
