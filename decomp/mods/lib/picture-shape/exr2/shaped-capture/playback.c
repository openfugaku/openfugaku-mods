#include "api.h"
#include "x70mod.h"
#include "playback_source.h"
#include "playback/engine/playback.h"
#include "capture/pipeline/async_configuration.h"
#include "fm_playback_decode.h"
#include <stddef.h>

/* Stock's playback wait record; the name is lib.json's alias. */
extern struct playback_wait playback_wait_state;

int playback_classify_source_format_capabilities(const void *parameters);
void playback_align_source_metadata_dimensions(struct playback_source_metadata *, const struct playback_source_image *);
unsigned int playback_set_aligned_source_geometry(void *, unsigned int, unsigned int, unsigned int, int);
void playback_configure_jpeg_mode1(const struct playback_jpeg_input *);

/* Use the smaller of stock's default/shared and alternate decoded-workspace
 * spans (playback_still_use_*_buffers), ending before compressed input.
 * Logical Exif sizes stay full. */
#define SHAPE_PLAYBACK_DECODE_BYTES (0x0c8ff800u - 0x0a172800u)
/* Desqueeze decodes canvases up to 9792 wide, and MATTE adds height as well
 * as width. Any such still whose aligned decode exceeds the shared workspace
 * is shifted. */
static unsigned int playback_decode_shift(unsigned int width, unsigned int height)
{
    return FM_playback_decode_shift(width, height, SHAPE_PLAYBACK_DECODE_BYTES);
}

void shape_align_playback_source(struct playback_source_metadata *metadata,
                                  const struct playback_source_image *image)
{
    struct playback_source_image decoded = *image;
    unsigned int shift = playback_decode_shift(image->width_1c, image->height_20);
    decoded.width_1c >>= shift;
    decoded.height_20 >>= shift;
    playback_align_source_metadata_dimensions(metadata, &decoded);
}
FM_HOOK_CALL(playback_still_prepare_thumbnail_metadata, playback_align_source_metadata_dimensions, 1, shape_align_playback_source);
FM_HOOK_CALL(playback_image_decode_source, playback_align_source_metadata_dimensions, 1, shape_align_playback_source);

unsigned int shape_set_playback_geometry(void *metadata, unsigned int width,
    unsigned int height, unsigned int reserved, int align_stride)
{
    unsigned int shift = playback_decode_shift(width, height);
    return playback_set_aligned_source_geometry(metadata, width >> shift,
        height >> shift, reserved, align_stride);
}
FM_HOOK_CALL(playback_still_prepare_thumbnail_metadata, playback_set_aligned_source_geometry, 1, shape_set_playback_geometry);
FM_HOOK_CALL(playback_image_decode_source, playback_set_aligned_source_geometry, 1, shape_set_playback_geometry);

typedef char shape_playback_downsample_layout[
    offsetof(struct playback_wait, value_34) == offsetof(struct channel9_parameters, downsample) ? 1 : -1];
void shape_configure_playback_jpeg(const struct playback_jpeg_input *input)
{
    const struct playback_source_image *image = shape_playback_stream_source();
    unsigned int shift = playback_decode_shift(image->width_1c, image->height_20);
    struct playback_jpeg_input decoded = *input;
    /* Thumbnail packets retain their own dimensions. The primary packet
     * describes the aligned half-size surface prepared above; channel9 needs
     * the original encoded dimensions plus its architectural downsample mode. */
    if (shift && input->width_10 == (((image->width_1c >> shift) + 15) & ~15u) &&
        input->height_12 == (((image->height_20 >> shift) + 7) & ~7u)) {
        decoded.width_10 = image->width_1c;
        decoded.height_12 = image->height_20;
    } else shift = 0;
    playback_configure_jpeg_mode1(&decoded);
    playback_wait_state.value_34 = shift;
}
FM_HOOK_CALL(playback_stream_configure_jpeg, playback_configure_jpeg_mode1, 1, shape_configure_playback_jpeg);

/* The source classifier reads the parsed primary-image record through its
 * format flags at 0x6a8 (stock 0x1d245ec..0x1d246f4). */
struct shape_playback_source {
    struct playback_source_image image;
    unsigned char unknown_480[0x6a8 - sizeof(struct playback_source_image)];
    unsigned int format_flags;
};
typedef char shape_playback_flags_offset[
    offsetof(struct shape_playback_source, format_flags) == 0x6a8 ? 1 : -1];

/* JPEG desqueeze can double a 4896x3264 capture. Stock rejects primary
 * widths above 4896 before starting the decoder. Keep all its format/depth,
 * minimum-size and panorama checks, extending only that still-image width
 * and height bound for composed canvases. The real dimensions remain in the
 * caller's record for allocation, decoding, scaling and the information
 * display. */
int shape_classify_playback_source(const struct shape_playback_source *source)
{
    unsigned int width = source->image.width_1c, height = source->image.height_20;
    int status = playback_classify_source_format_capabilities(source);
    /* An oversized primary returns either 1 (thumbnail fallback) or 2,
     * depending on option 0x16. Retain the independent format/depth and
     * forced-thumbnail checks before accepting either width rejection.
     * Flags 0x60 select the separate panorama limits and remain stock. */
    if ((status == 1 || status == 2) && source->image.value_15 >= 2 &&
        (source->image.value_37 == 2 || source->image.value_37 == 3) &&
        source->image.value_38 != 2 && !(source->format_flags & 0x60) &&
        width > 4896 && width <= 16384 && height >= 120 && height <= 16384 &&
        !(width & 15) && !(height & 7))
        return 0;
    return status;
}
FM_HOOK_CALL(playback_decode_classify_source, playback_classify_source_format_capabilities, 1, shape_classify_playback_source);
FM_HOOK_CALL(playback_image_decode_source, playback_classify_source_format_capabilities, 1, shape_classify_playback_source);
FM_HOOK_CALL(playback_batch_parse_primary_image, playback_classify_source_format_capabilities, 1, shape_classify_playback_source);
FM_HOOK_CALL(playback_media_source_is_available, playback_classify_source_format_capabilities, 1, shape_classify_playback_source);

/* Stock playback_prepare_image_warp rounds a destination width that is not a
 * multiple of 16 up and widens the source by the same factor. Photos narrower
 * than the display (5:4 fits 600 wide, 3:4 fits 360) then read past the end
 * of each source row into the next. Round the destination first, keeping the
 * source inside the photo: the same box, stretched by under 16 pixels. */
int shape_prepare_playback_warp(struct playback_image_parameters *parameters)
{
    struct playback_image_parameters adjusted = *parameters;
    unsigned int aligned = (adjusted.width_10 + 15) & ~15u;
    if ((adjusted.width_10 & 15) && adjusted.width_10 > 1 &&
        (unsigned long long)adjusted.width_08 * aligned / adjusted.width_10 > adjusted.value_18)
        adjusted.width_10 = aligned;
    /* Stock also rounds the output height to eight rows and expands the
     * source proportionally. A wide JPEG can then sample below its decoded
     * allocation (6128x3264 becomes 6128x3272 for a 1440x768 output).
     * Align the output first, preserving the decoder's source height. Keep
     * stock's two explicit 320-wide thumbnail exceptions. */
    if ((adjusted.height_14 & 7) && adjusted.height_14 > 1 &&
        !(adjusted.width_08 == 320 && adjusted.width_10 == 720 &&
          ((adjusted.height_0c == 48 && adjusted.height_14 == 108) ||
           (adjusted.height_0c == 72 && adjusted.height_14 == 162))))
        adjusted.height_14 = (adjusted.height_14 + 7) & ~7u;
    return playback_prepare_image_warp(&adjusted);
}
FM_HOOK_CALL(playback_process_image_buffer_by_mode, playback_prepare_image_warp, 1, shape_prepare_playback_warp);
FM_HOOK_CALL(playback_process_image_buffer_by_mode, playback_prepare_image_warp, 2, shape_prepare_playback_warp);

/* EXR II playback marks a JPEG ready for its camera-only actions, RAW
 * Conversion among them, only when playback_is_allowed_mode_pair lists its
 * Exif size. A shaped capture keeps one stock edge (4896x1808 at 65:24, or
 * 4352x3264 at 4:3), so treat it as the stock size it was cropped from.
 * The RAF beside it is unchanged, and conversion develops from that RAF. */
int playback_is_allowed_mode_pair(int width, int height);
void playback_check_metadata_identity(int *, int *, int *, const void *, int);
void playback_search_classify_identity(const void *, void *);
static const unsigned short shape_stock_sizes[][2] = {
    {4896, 3264}, {3456, 2304}, {2496, 1664},
};
int shape_playback_allowed_size(int width, int height)
{
    unsigned int w = (unsigned short)width, h = (unsigned short)height, i;
    if (playback_is_allowed_mode_pair(width, height)) return 1;
    if ((w & 15) || (h & 7)) return 0;
    for (i = 0; i < sizeof shape_stock_sizes / sizeof *shape_stock_sizes; i++) {
        unsigned int stock_w = shape_stock_sizes[i][0], stock_h = shape_stock_sizes[i][1];
        if ((w == stock_w && h && h < stock_h) || (h == stock_h && w && w < stock_w))
            return playback_is_allowed_mode_pair(stock_w, stock_h);
    }
    return 0;
}
FM_HOOK_CALL(playback_check_metadata_identity, playback_is_allowed_mode_pair, 1, shape_playback_allowed_size);
FM_HOOK_CALL(playback_search_classify_identity, playback_is_allowed_mode_pair, 1, shape_playback_allowed_size);

/* Stock RESIZE (playback_channel_configure_main_view) takes its output size
 * from a fixed table keyed by playback_classify_aspect_ratio: 3:2, 16:9 or
 * 1:1 at M, S or 640. A FujiMod crop falls into the nearest class and is
 * stretched to that class's shape (65:24 L becomes 768x432). Instead,
 * keep the edge the crop shares with its stock L/M/S frame and scale the
 * other edge by the same factor, aligned to the encoder's 16x8 blocks. This
 * gives the size the crop would have had if shot at the requested size.
 * Photos at a size stock lists (3:2, 16:9, 1:1) keep the stock path. */
struct shape_resize_source {
    unsigned int unknown_00;
    unsigned short width, height;
    unsigned char unknown_08[0x1c - 8];
    unsigned int dimensions[2];
    unsigned char unknown_24[0x1d8 - 0x24];
    unsigned short output_width, output_height, stride;
};
typedef char shape_resize_source_output[
    offsetof(struct shape_resize_source, output_width) == 0x1d8 ? 1 : -1];
struct shape_resize_request {
    unsigned int pixels;
    int option;
    unsigned int destination_width, destination_height, width, height, stride, columns;
    unsigned short crop[4];
    unsigned char flag, orientation, secondary, unknown_2b;
    int (*completion)(void);
};
typedef char shape_resize_request_size[sizeof(struct shape_resize_request) == 0x30 ? 1 : -1];

static unsigned int shape_round(unsigned int value, unsigned int numerator,
                                unsigned int denominator, unsigned int step)
{
    unsigned int scaled = (value * numerator + denominator * step / 2) / (denominator * step) * step;
    return scaled ? scaled : step;
}

static const unsigned short shape_resize_sizes[][2] = {
    {4896, 3264}, {3456, 2304}, {2496, 1664}, {768, 512},
};

/* The stock 3:2 L/M/S frame a FujiMod crop keeps one edge of, or -1. */
static int shape_resize_base(unsigned int w, unsigned int h)
{
    int i;
    if ((w & 15) || (h & 7) || playback_is_allowed_mode_pair(w, h)) return -1;
    for (i = 0; i < 3; i++)
        if ((w == shape_resize_sizes[i][0] && h && h < shape_resize_sizes[i][1]) ||
            (h == shape_resize_sizes[i][1] && w && w < shape_resize_sizes[i][0]))
            return i;
    return -1;
}

/* Stock has no sizes for its 4:3 class (4:3 and 5:4 request 0x0). Class a
 * FujiMod crop as 3:2 so stock requests the 3:2 M, S or 640 target, which
 * shape_resize_parameters then scales to the crop's proportions. */
unsigned int shape_resize_class(unsigned int width, unsigned int height)
{
    return shape_resize_base(width, height) >= 0 ? 0x18000 : playback_classify_aspect_ratio(width, height);
}
FM_HOOK_CALL(playback_channel_configure_main_view, playback_classify_aspect_ratio, 1, shape_resize_class);

void shape_resize_parameters(const struct playback_image_parameters *parameters)
{
    struct shape_resize_request request = *(const struct shape_resize_request *)parameters;
    struct shape_resize_source *source = (void *)playback_get_source_dimensions();
    unsigned int w = source->dimensions[0], h = source->dimensions[1], width, height;
    int base = shape_resize_base(w, h), target;
    for (target = 1; target < 4 && shape_resize_sizes[target][0] != request.width; target++);
    if (base < 0 || target >= 4 || target <= base) {
        playback_set_image_parameters(parameters);
        return;
    }
    if (w == shape_resize_sizes[base][0]) {
        width = shape_resize_sizes[target][0];
        height = shape_round(h, width, w, 8);
    } else {
        height = shape_resize_sizes[target][1];
        width = shape_round(w, height, h, 16);
    }
    request.width = request.columns = width;
    request.height = height;
    source->output_width = width;
    source->output_height = height;
    source->stride = width;
    playback_set_image_parameters((const void *)&request);
}
FM_HOOK_CALL(playback_channel_configure_main_view, playback_set_image_parameters, 1, shape_resize_parameters);

/* playback_decode_exif_metadata looks the photo's Exif size up in the
 * playback_is_allowed_mode_pair table to get its size code (8 L, 7 M, 6 S,
 * 3 for 640) and stores 9, the panorama code, for any other size. RESIZE
 * offers only the sizes below that code, so a 65:24 L photo offers only 640.
 * Give a FujiMod crop the code of the stock frame it was cut
 * from. The hook runs on the copy that follows the lookup on both paths. */
void app_copy_text(void *destination, const void *source, unsigned int size);
void shape_decode_size_code(void *destination, const void *source, unsigned int size)
{
    static const unsigned char codes[] = {8, 7, 6};
    unsigned char *record = (unsigned char *)destination - 0x52;
    unsigned int *code = (unsigned int *)(record + 0x88);
    int base = shape_resize_base(*(unsigned int *)record, *(unsigned int *)(record + 4));
    if (*code == 9 && base >= 0) *code = codes[base];
    app_copy_text(destination, source, size);
}
FM_HOOK_CALL(playback_decode_exif_metadata, app_copy_text, 1, shape_decode_size_code);
