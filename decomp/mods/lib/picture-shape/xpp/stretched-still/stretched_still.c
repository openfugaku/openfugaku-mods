/* A still saved at the selected stretch: rows of the developed picture are averaged in place, so
 * the width stands and the height is divided by the factor. It runs after every other callback
 * of the encoder input. */
#include "fm_event.h"
#include "../../include/fm_capture_geometry.h"
#include "../../include/fm_picture_aspect.h"
#include "fm_jpeg_input.h"
#include "fm_encoded_exif.h"
#include "fm_caches.h"
#include "fm_crop_rows.h"
#include "fm_crop_window.h"

#pragma GCC target("general-regs-only")

enum {
    REC_MODE = 3,
    PREVIEW_WIDTH = 320,
    PREVIEW_HEIGHT = 240,
    PREVIEW_ACTIVE_Y = 13,
    PREVIEW_ACTIVE_HEIGHT = 213,
    JPEG_ENCODER_PRIORITY = 300,
    /* Y0 Y1 Cb Cr in each pixel pair, the X-T20's plane order. */
    PLANE_ORDER = 0x03020100,
};

extern volatile unsigned char ui_mode;

static int descriptor_window_valid(const struct FM_StillJpegDescriptor *descriptor)
{
    return descriptor->source && descriptor->pitch && descriptor->pitch <= UINT32_MAX / 2u &&
        descriptor->width >= 2u && descriptor->height <= 16384u &&
        descriptor->height >= 2u && descriptor->width % 2u == 0u &&
        descriptor->x <= descriptor->pitch &&
        descriptor->width <= descriptor->pitch - descriptor->x;
}

static void stretch_encoder_input(struct FM_StillJpegCall *call)
{
    struct FM_StillJpegDescriptor *descriptor = call->descriptor;
    const struct FM_StillJpegDescriptor *input = &call->input;
    unsigned int ratio, output_height, stride, input_bytes, output_bytes;
    unsigned char *source;
    int preview, packed_preview;
    if (!descriptor || ui_mode != REC_MODE ||
        (ratio = FM_CaptureFormats_geometry().desqueeze) <= 100u ||
        !descriptor_window_valid(descriptor)) return;

    preview = input->pitch == PREVIEW_WIDTH && input->width == PREVIEW_WIDTH &&
        input->height >= 80u && input->height <= PREVIEW_HEIGHT &&
        input->x == 0 && input->y == 0;
    packed_preview = preview && input->height == PREVIEW_HEIGHT;
    if (preview) {
        const struct FM_PictureAspect aspect = FM_PictureShape_aspect();
        /* The stock 3:2 preview carries a 213-row picture in a 240-row
         * letterbox. Other aspect adapters may already have cropped/packed it. */
        if (aspect.width == 3u && aspect.height == 2u &&
            descriptor->x == 0u && descriptor->y == 0u &&
            descriptor->width == PREVIEW_WIDTH && descriptor->height == PREVIEW_HEIGHT &&
            packed_preview) {
            descriptor->y = PREVIEW_ACTIVE_Y;
            descriptor->height = PREVIEW_ACTIVE_HEIGHT;
        }
    } else if (input->width < 1000u || input->height < 1000u) {
        return;
    }
    if (!descriptor_window_valid(descriptor)) return;

    output_height = FM_crop_reduced_height(descriptor->height, ratio, !preview);
    stride = descriptor->pitch * 2u;
    unsigned int available = (UINT32_MAX - descriptor->source) / stride;
    if (!FM_crop_rows_valid(stride, descriptor->width, descriptor->height, output_height) ||
        descriptor->y > available || descriptor->height > available - descriptor->y ||
        (packed_preview && (descriptor->pitch != PREVIEW_WIDTH || available < PREVIEW_HEIGHT ||
                            descriptor->y + descriptor->height > PREVIEW_HEIGHT)))
        return;
    if (!preview && FM_PictureMetadata_rewriteDimensions(
            input->destination, descriptor->width, descriptor->height,
            descriptor->width, output_height) != 2u)
        return;

    source = (unsigned char *)descriptor->source;
    input_bytes = packed_preview ? input->height * stride : descriptor->height * stride;
    output_bytes = packed_preview ? PREVIEW_HEIGHT * stride : output_height * stride;
    /* The stock plane's rows. */
    FM_Caches_transferEnclosing(source + (packed_preview ? 0u : descriptor->y) * stride,
                                input_bytes, FM_CACHES_INVALIDATE, FM_CACHES_MAY_WALK);
    if (!FM_crop_reduce_rows(source + descriptor->y * stride + descriptor->x * 2u,
                             stride, descriptor->width, descriptor->height, output_height))
        return;
    if (packed_preview) {
        unsigned int packed_y = (PREVIEW_HEIGHT - output_height) / 2u;
        FM_crop_move_rows(source, descriptor->pitch, descriptor->x, descriptor->y,
                          packed_y, descriptor->width, output_height);
        FM_crop_clear_bars(source, descriptor->pitch, PREVIEW_WIDTH, PREVIEW_HEIGHT,
                           descriptor->x, packed_y, descriptor->width, output_height,
                           PLANE_ORDER);
        descriptor->x = 0;
        descriptor->y = 0;
        descriptor->width = PREVIEW_WIDTH;
        descriptor->height = PREVIEW_HEIGHT;
        FM_Caches_transferEnclosing(source, output_bytes, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK);
    } else {
        FM_Caches_transferEnclosing(source + descriptor->y * stride, output_bytes, FM_CACHES_CLEAN, FM_CACHES_MAY_WALK);
        descriptor->height = output_height;
    }
}

static void register_stretch_callback(void)
{
    (void)FM_StillJpeg_registerInput(stretch_encoder_input, JPEG_ENCODER_PRIORITY);
}
FM_ON(FM_BootSettings, register_stretch_callback);
