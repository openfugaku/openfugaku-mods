#include "x70mod.h"
#include "fm_event.h"
#include "fm_still_run_events.h"
#include "x70mod.h"
#include "api.h"
#include "x70_record_metadata.h"
#include "fm_exr2_picture_shape.h"
#include "fm_aspect_bounds.h"
#include "media/image_work.h"
#include "media/metadata.h"
#include "media/exif_tables.h"
#include "media/tiff_values.h"
#include "media/format_tables.h"
#include "capture/frame/current_frame_processing_requests.h"
#include "ui/record/ui_input_settings.h"
#include "fm_capture_crop_target.h"
#include "fm_caches.h"
#include "fm_exr2_canvas.h"
#include "fm_jpeg_canvas.h"
#include "fm_warp_window.h"
#include "fm_ui_input.h"

#define PREVIEW_WIDTH 320u
#define PREVIEW_HEIGHT 240u

/* The composed canvas's descriptor, owned below; the wait hook releases it. */
static unsigned int compose_pending;

extern const unsigned short metadata_raf_tags[];

static void restore_output_limit(void);

/* EXR II playback only marks a RAF ready for RAW CONVERSION when its
 * preview has the stock 1920x1280 Exif geometry (X-E2 4.11 identity check
 * 0x01d41508). Keep the RAF preview's encoder inputs stock; the preview
 * MakerNote (lib/capture-crop) still carries the crop. */
static int is_stock_raf_preview(unsigned int width, unsigned int height)
{
    return width == 1920 && height == 1280;
}

/* The selected crop inside the stock 320x240 preview plane, which carries
 * the camera's native aspect field on a 4:3 canvas: native 16:9 and 1:1 use
 * centered fields, other values the stock 3:2 field. The plane already has
 * the stock teleconversion in its pixels, but not DIGITAL CROP's. Returns 0
 * when the field is the photo. */
static int preview_crop(struct FM_crop_rectangle *crop)
{
    struct FM_capture_crop policy;
    unsigned int width = PREVIEW_WIDTH, height, left, top;
    FM_capture_crop_current(&policy);
    policy.zoom_numerator = 100;
    policy.zoom_denominator = FM_capture_crop_digital_zoom();
    if (policy.aspect_width == 3 && policy.aspect_height == 2 && policy.zoom_denominator == 100) return 0;
    if (FM_UI_INPUT(aspect) == 3) {
        width = PREVIEW_HEIGHT;
        height = PREVIEW_HEIGHT;
    } else if (FM_UI_INPUT(aspect) == 2)
        height = (PREVIEW_WIDTH * 9 / 16 + 1) & ~1u;
    else
        height = (PREVIEW_WIDTH * 2 / 3 + 1) & ~1u;
    left = ((PREVIEW_WIDTH - width) / 2) & ~7u;
    top = ((PREVIEW_HEIGHT - height) / 2) & ~1u;
    if (!FM_capture_crop_bounds(&policy, width, height, crop)) return 0;
    crop->left += left;
    crop->right += left;
    crop->top += top;
    crop->bottom += top;
    return crop->right <= PREVIEW_WIDTH && crop->bottom <= PREVIEW_HEIGHT;
}

/* Playback shows the JPEG's 160x120 thumbnail and 320x240 preview before it
 * has decoded the photo. Both are encoded from the stock preview plane, which is
 * the uncropped field: an added aspect ratio's picture appeared whole and
 * then jumped to its shape (X-E2S 1.11 camera). Paint what lies outside the
 * crop black in that plane, as stock paints its own aspect margins there
 * (record_background_fill_aspect_margins), then let stock encode it. Only the
 * two encodes read the plane, and the next frame writes it whole. Painting it
 * again for the second encode changes nothing. */
static void mask_preview(unsigned char *plane, unsigned int stride)
{
    struct FM_crop_rectangle crop;
    unsigned int x, y, left, right;
    if (!preview_crop(&crop)) return;
    /* One word holds two pixels: Y0, Y1, Cb, Cr. */
    left = (crop.left + 1) & ~1u;
    right = crop.right & ~1u;
    /* The image engine wrote the plane and the encoder reads it. The stock preview plane's rows. */
    FM_Caches_transferEnclosing(plane, ((PREVIEW_HEIGHT - 1) * stride + PREVIEW_WIDTH) * 2,
                       FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    for (y = 0; y < PREVIEW_HEIGHT; ++y) {
        unsigned int *row = (unsigned int *)(plane + y * stride * 2);
        int inside = y >= crop.top && y < crop.bottom;
        for (x = 0; x < PREVIEW_WIDTH; x += 2) {
            if (inside && x == left) x = right;
            if (x < PREVIEW_WIDTH) row[x / 2] = (128u << 24) | (128u << 16);
        }
    }
    FM_Caches_transferEnclosing(plane, ((PREVIEW_HEIGHT - 1) * stride + PREVIEW_WIDTH) * 2,
                       FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

static void mask_capture_preview(const struct image_input *input)
{
    const struct current_resize_packet *stock;
    unsigned int stride;
    if (!input) return;
    if (input->width != PREVIEW_WIDTH || input->height != PREVIEW_HEIGHT || !input->data) return;
    stock = (const struct current_resize_packet *)input->first;
    if (stock) {
        stride = stock->source_half_stride;
        if ((unsigned char *)stock->source_address != input->data || stock->mode != 1 || stock->shift ||
            stock->source_width != PREVIEW_WIDTH || stock->source_height != PREVIEW_HEIGHT ||
            stride < PREVIEW_WIDTH || stock->scale_x != 4096 || stock->scale_y != 4096 ||
            stock->margin_x || stock->margin_y || stock->distortion)
            return;
    } else
        stride = PREVIEW_WIDTH + input->unknown_04;
    mask_preview((unsigned char *)input->data, stride);
}

/* The JPEG thumbnail is stock's own reduction of the preview plane, so it
 * needs the plane masked first. The RAF preview's thumbnail comes from a
 * 640x480 plane and stays stock. */
static void mask_capture_thumbnail(const struct image_input *input)
{
    const struct current_resize_packet *stock;
    if (!input || !input->first || input->width != 160 || input->height != 120)
        return;
    stock = (const struct current_resize_packet *)input->first;
    if (!input->data || input->data != (const unsigned char *)stock->source_address || stock->mode != 1 ||
        stock->source_width != PREVIEW_WIDTH || stock->source_height != PREVIEW_HEIGHT || stock->shift != 1 ||
        stock->source_half_stride != PREVIEW_WIDTH ||
        stock->scale_x != 4096 || stock->scale_y != 4096 ||
        stock->destination_address || stock->destination_half_stride != 160 ||
        stock->destination_width != 160 || stock->destination_height != 120 ||
        stock->destination_max_x != 159 || stock->destination_max_y != 119 ||
        stock->margin_x || stock->margin_y || stock->distortion ||
        stock->source_max_x >= PREVIEW_WIDTH || stock->source_max_y >= PREVIEW_HEIGHT)
        return;
    mask_preview((unsigned char *)input->data, PREVIEW_WIDTH);
}

static int release_canvas_after_wait(unsigned int mask, unsigned int *events, int timeout)
{
    int result = dispatch_wait_current_all(mask, events, timeout);
    restore_output_limit();
    if (compose_pending) {
        compose_pending = 0;
        FM_Exr2Canvas_finish();
    }
    return result;
}

/* These hooks are at recording encoder call sites, not the shared codec
 * entry: movie encoding, playback export and USB previews remain stock.
 * Small stock thumbnails retain their prescribed 160x120 format. */
static int prepare_desqueeze_input(const struct image_input *input,
                                   struct image_input *adjusted,
                                   struct current_resize_packet *packet,
                                   unsigned int ratio)
{
    unsigned int output_width, scale_numerator, maximum_scale;
    if (!input || input->width < 640 || input->height < 360 || ratio <= 100)
        return 0;
    *adjusted = *input;
    if (input->first) {
        *packet = *(const struct current_resize_packet *)input->first;
        /* Retain the stock source bounds and lens correction. */
        if (packet->destination_width != input->width ||
            packet->destination_height != input->height ||
            packet->margin_x || packet->margin_y) return 0;
    } else {
        /* The direct encoder normally has no Resize packet. Use the same
         * stock streaming path at unity so adjusted width retains row pitch
         * and packed chroma. */
        struct current_resize_packet unity = {
            .mode = 1, .scale_x = 4096, .scale_y = 4096,
            .source_address = (unsigned int)input->data,
            .source_half_stride = input->width + input->unknown_04,
            .source_width = input->width, .source_height = input->height,
            .source_max_x = input->width - 1, .source_max_y = input->height - 1
        };
        *packet = unity;
    }
    /* Expand horizontally; JPEG/Resize widths require 16-pixel alignment. */
    output_width = ((input->width * ratio + 1599) / 1600) * 16;
    /* Q12 rounding upward can put the last sample outside the retained
     * source limit. Shorten the step, including for stock resize packets. */
    scale_numerator = packet->scale_x * (input->width - 1);
    packet->scale_x = scale_numerator / (output_width - 1);
    maximum_scale = (packet->source_max_x >> packet->shift) * 4096 / (output_width - 1);
    if (packet->scale_x > maximum_scale) packet->scale_x = maximum_scale;
    packet->destination_width = output_width;
    packet->destination_height = input->height;
    packet->destination_half_stride = output_width;
    packet->destination_max_x = output_width - 1;
    packet->destination_max_y = input->height - 1;
    adjusted->width = output_width; adjusted->height = input->height;
    adjusted->unknown_04 = 0;
    adjusted->first = (unsigned int)packet;
    return 1;
}

/* Source offsets are read from the verified stock TIFF rules rather than
 * maintaining another opaque Exif layout. The stock writer emits these
 * LONG scalar dimensions at ExifImageWidth/ExifImageHeight. */
static unsigned int *exif_dimension(unsigned char *metadata, unsigned int tag)
{
    const struct tiff_value_rule *rules = (const struct tiff_value_rule *)exif_select_ifd_table(1);
    unsigned int count = exif_ifd_table_count(1), i;
    for (i = 0; i < count; ++i)
        if (rules[i].tag == tag && rules[i].type == 4 && rules[i].offset >= 0 &&
            (unsigned int)rules[i].offset + 4 <= sizeof ((struct image_work *)0)->metadata_5d8)
            return (unsigned int *)(metadata + rules[i].offset);
    return 0;
}

/* Stock develops these itself; every other proportion is cropped from its 3:2 still. */
static bool stock_aspect(struct FM_PictureAspect aspect)
{
    return FM_PictureAspect_equal(aspect, 3, 2) || FM_PictureAspect_native(aspect) != FM_CAMERA_ASPECT_3_2;
}

/* The encoder window inside a stock-sized still of width x height: DIGITAL
 * CROP's centered window (the zoom the pixels do not already have), then the
 * selected aspect centered inside it, the width a multiple of 16 and the
 * height of 8. 0 when the photo is the whole still. */
static int shape_bounds(struct FM_PictureAspect aspect, unsigned int width, unsigned int height,
                        struct FM_crop_rect *bounds)
{
    unsigned int zoom = FM_capture_crop_digital_zoom(), left = 0, top = 0;
    if (zoom > 100) {
        unsigned int zoomed_width = (width * 100 / zoom) & ~15u, zoomed_height = (height * 100 / zoom) & ~7u;
        if (!zoomed_width || !zoomed_height) return 0;
        left = ((width - zoomed_width) / 2) & ~1u;
        top = ((height - zoomed_height) / 2) & ~1u;
        width = zoomed_width;
        height = zoomed_height;
    }
    if (stock_aspect(aspect)) {
        bounds->left = 0;
        bounds->top = 0;
        bounds->width = width;
        bounds->height = height;
    } else {
        *bounds = (struct FM_crop_rect){0, 0, width, height};
        if (!width || !height || width > 16384 || height > 16384 ||
            !FM_aspect_fit(bounds, aspect.width, aspect.height, 16, 8)) return 0;
    }
    bounds->left += left;
    bounds->top += top;
    return zoom > 100 || !stock_aspect(aspect);
}

/* Encoded size of a stock-sized primary image after crop and desqueeze;
 * the same arithmetic as crop_input and prepare_desqueeze_input. */
static void shaped_size(unsigned int *width, unsigned int *height)
{
    struct FM_crop_rect bounds;
    unsigned int ratio = FM_CaptureFormats_geometry().desqueeze;
    struct FM_PictureAspect aspect = FM_PictureShape_aspect();
    if (*width < 640 || *height < 360) return;
    if (shape_bounds(aspect, *width, *height, &bounds)) {
        *width = bounds.width; *height = bounds.height;
    }
    if (ratio > 100) *width = ((*width * ratio + 1599) / 1600) * 16;
}

/* Stock fills the Exif dimensions from the capture geometry while it builds
 * the record metadata, after the encoder inputs exist; follow the shape. */
static void shape_record_metadata(const struct x70_record_metadata *event)
{
    unsigned int *width, *height, w, h;
    struct capture_common_metadata *common=event->common;
    width = exif_dimension((unsigned char *)common, 0xa002);
    height = exif_dimension((unsigned char *)common, 0xa003);
    if (!width || !height) return;
    w = *width; h = *height;
    if (is_stock_raf_preview(w, h)) return;
    shaped_size(&w, &h);
    *width = w; *height = h;
}
X70_SHARED static struct x70_record_metadata_observer metadata_observer={.completed=shape_record_metadata};
X70_SHARED int shape_metadata_status;
static void observe_metadata(void)
{ shape_metadata_status=x70_record_metadata_observe(&metadata_observer); }
FM_ON(FM_BootScreenOn, observe_metadata);

/* Lens correction (ImageRadialResult, image_radial_state.h) measures each
 * sample's radius from the optical axis at limit/2 in source pixels: words 5
 * and 6 are its horizontal and vertical limits. RAW+JPEG development attaches
 * the stock record to the compression packet (record_current_resize_planes),
 * so a cropped source needs the axis moved by the crop origin. Image work
 * keeps only the packet's pointer and the warp is configured after this hook
 * returns, so each encoder input owns a static copy. */
static struct current_resize_distortion crop_distortion[2];
static int crop_correction(struct current_resize_packet *packet, unsigned int left, unsigned int top,
                           struct current_resize_distortion *copy)
{
    if (!packet->distortion) return 1;
    *copy = *(const struct current_resize_distortion *)packet->distortion;
    if (copy->words[5] < 2 * left || copy->words[6] < 2 * top) return 0;
    copy->words[5] -= 2 * left;
    copy->words[6] -= 2 * top;
    packet->distortion = copy;
    return 1;
}

/* The developed-plane pass needs the same selected crop before Resize. */
static int saved_crop(uint32_t width, uint32_t height, FM_StillRect *saved)
{
    struct FM_crop_rect crop;
    if (!shape_bounds(FM_PictureShape_aspect(), width, height, &crop) || (crop.width == width && crop.height == height))
        return 0;
    /* The encoder takes x offsets in steps of 8. */
    *saved = (FM_StillRect){crop.left & ~7u, crop.top, crop.width, crop.height};
    return 1;
}

static void saved_window(const struct FM_StillSavedWindowAsked *asked)
{
    if (saved_crop(asked->width, asked->height, asked->saved))
        *asked->answered = true;
}
FM_ON(FM_StillSavedWindowAsked, saved_window);

/* The part of a whole width x height 3:2 plane that the JPEG saves, for the
 * RAF preview's passes: the JPEG's own Resize packet comes later. */
static void picture_window(const struct FM_StillPictureWindowAsked *asked)
{
    const struct FM_PictureAspect aspect = FM_PictureShape_aspect(), full = {3, 2};
    struct FM_crop_rect crop;
    unsigned int full_width, full_height, saved_width, saved_height, x, y;
    const unsigned int size = (unsigned int)FM_UI_INPUT(ea_pixel);
    if (!stock_aspect(aspect)) {
        if (saved_crop(asked->width, asked->height, asked->saved))
            *asked->answered = true;
        return;
    }
    if (!FM_PictureShape_stockDimensions(size, full, &full_width, &full_height) ||
        !FM_PictureShape_stockDimensions(size, aspect, &saved_width, &saved_height))
        return;
    if (shape_bounds(aspect, saved_width, saved_height, &crop)) {     /* DIGITAL CROP */
        saved_width = crop.width;
        saved_height = crop.height;
    }
    if (saved_width >= full_width && saved_height >= full_height)
        return;
    const unsigned int span_width = FM_warp_saved_span(asked->width, full_width, saved_width, &x);
    const unsigned int span_height = FM_warp_saved_span(asked->height, full_height, saved_height, &y);
    *asked->saved = (FM_StillRect){x, y, span_width, span_height};
    *asked->answered = true;
}
FM_ON(FM_StillPictureWindowAsked, picture_window);

/* Added aspects: the capture stays stock 3:2; the encoder input is a
 * centered crop of it. With a Resize packet, crop its destination and the
 * matching source rectangle; without one, read the crop through a unity
 * packet over the stock buffer, retaining row pitch and packed chroma. */
static int crop_input(const struct image_input *input, struct image_input *adjusted,
                      struct current_resize_packet *packet, struct current_resize_distortion *correction,
                      struct FM_PictureAspect aspect)
{
    struct FM_crop_rect bounds;
    struct FM_warp_axis horizontal, vertical;
    unsigned int pitch, left, top, width, height;
    if (!input || input->width < 640 || input->height < 360 ||
        !shape_bounds(aspect, input->width, input->height, &bounds) ||
        (bounds.width == input->width && bounds.height == input->height))
        return 0;
    if (input->first) {
        *packet = *(const struct current_resize_packet *)input->first;
        if (packet->destination_width != input->width ||
            packet->destination_height != input->height ||
            packet->margin_x || packet->margin_y || !packet->scale_x || !packet->scale_y) return 0;
    } else {
        struct current_resize_packet unity = {
            .mode = 1, .scale_x = 4096, .scale_y = 4096,
            .source_address = (unsigned int)input->data,
            .source_half_stride = input->width + input->unknown_04,
            .source_width = input->width, .source_height = input->height,
            .source_max_x = input->width - 1, .source_max_y = input->height - 1
        };
        *packet = unity;
    }
    horizontal = (struct FM_warp_axis){bounds.left, bounds.width, input->width, packet->scale_x,
        packet->shift, 2, packet->source_width, packet->source_max_x};
    vertical = (struct FM_warp_axis){bounds.top, bounds.height, input->height, packet->scale_y,
        packet->shift, 1, packet->source_height, packet->source_max_y};
    /* Destination pixels map to source pixels at scale/4096. */
    width = FM_warp_window_extent(&horizontal, packet->distortion != 0);
    height = FM_warp_window_extent(&vertical, packet->distortion != 0);
    packet->scale_x = horizontal.scale;
    packet->scale_y = vertical.scale;
    /* Stock image_warp_build_parameters requires a 16-byte source address
     * with explicit bounds (0x97b21c): eight-pixel-aligned left edges. */
    left = (FM_warp_window_start(&horizontal, width) + 4) & ~7u;
    if (left + width > packet->source_width) left = (packet->source_width - width) & ~7u;
    top = FM_warp_window_start(&vertical, height);
    if (!crop_correction(packet, left, top, correction)) return 0;
    pitch = packet->source_half_stride;
    packet->source_address += (top * pitch + left) * 2;
    packet->source_width = width; packet->source_height = height;
    /* Stock limit rule (current_frame_requests.c): the engine samples to
     * ((extent >> shift) - 1) << shift. */
    packet->source_max_x = ((width >> packet->shift) - 1) << packet->shift;
    packet->source_max_y = ((height >> packet->shift) - 1) << packet->shift;
    packet->destination_width = bounds.width; packet->destination_height = bounds.height;
    packet->destination_half_stride = bounds.width;
    packet->destination_max_x = bounds.width - 1; packet->destination_max_y = bounds.height - 1;
    *adjusted = *input;
    adjusted->width = bounds.width; adjusted->height = bounds.height;
    adjusted->unknown_04 = 0;
    adjusted->first = (unsigned int)packet;
    return 1;
}

/* Crop, then desqueeze, one encoder input. Returns the input to encode. */
static const struct image_input *shape_input(const struct image_input *input, struct image_input *cropped,
    struct current_resize_packet *crop_packet, struct current_resize_distortion *correction,
    struct image_input *expanded, struct current_resize_packet *expand_packet,
    struct FM_PictureAspect aspect, unsigned int ratio)
{
    if (input && is_stock_raf_preview(input->width, input->height)) return input;
    if (crop_input(input, cropped, crop_packet, correction, aspect)) input = cropped;
    if (prepare_desqueeze_input(input, expanded, expand_packet, ratio)) input = expanded;
    return input;
}

/* A registered matte composer, if any, replaces the shaped photograph's
 * encoder input with a larger composed canvas. It sees the photograph after
 * this library's crop and desqueeze work; returning 0 leaves stock alone. */
struct compose_slot {
    struct image_input input;
    struct current_resize_packet packet;
    struct metadata_limits *limit;
    unsigned int limit_size;
    unsigned int used;
};
static struct compose_slot compose_slot;

static void restore_output_limit(void)
{
    if (!compose_slot.limit) return;
    compose_slot.limit->size = compose_slot.limit_size;
    compose_slot.limit = 0;
}

/* The selected profile's limit is per pixel for the stock capture. Keep its
 * measured bytes-per-pixel class over the composed canvas's larger count; the
 * stock encoder then raises the capacity by its usual 25%. */
static void widen_output_limit(const struct image_input *source, const struct image_input *canvas)
{
    struct metadata_limits *limits = (struct metadata_limits *)source->flags;
    unsigned long long source_pixels = (unsigned long long)source->width * source->height;
    unsigned long long canvas_pixels = (unsigned long long)canvas->width * canvas->height;
    if (!limits || !limits->size || !source_pixels || canvas_pixels <= source_pixels) return;
    compose_slot.limit = limits;
    compose_slot.limit_size = limits->size;
    limits->size = (unsigned int)(((unsigned long long)limits->size * canvas_pixels +
                                  source_pixels - 1) / source_pixels);
}


static const struct image_input *compose_primary(const struct image_input *input)
{
    if (!input) return input;
    restore_output_limit();
    if (FM_Exr2Canvas_compose(input, &compose_slot.input, &compose_slot.packet)) {
        widen_output_limit(input, &compose_slot.input);
        FM_StillJpeg_noteCanvas(compose_slot.input.width, compose_slot.input.height);
        compose_slot.used = 1;
        compose_pending = 1;
        return &compose_slot.input;
    }
    compose_slot.used = 0;
    return input;
}

void desqueeze_setup_descriptors(struct image_work *image, unsigned char *source,
    const struct image_input *thumbnail, const struct image_input *primary,
    const struct image_input *secondary, unsigned int scale, unsigned int order,
    unsigned int flags, unsigned int kind, int initialize)
{
    struct image_input crop[2], expand[2];
    struct current_resize_packet crop_packet[2], expand_packet[2];
    struct FM_PictureAspect aspect = FM_PictureShape_aspect();
    unsigned int ratio = FM_CaptureFormats_geometry().desqueeze;
    const struct image_input *main = shape_input(primary, &crop[0], &crop_packet[0], &crop_distortion[0], &expand[0], &expand_packet[0], aspect, ratio);
    const struct image_input *preview = shape_input(secondary, &crop[1], &crop_packet[1], &crop_distortion[1], &expand[1], &expand_packet[1], aspect, ratio);
    main = compose_primary(main);
    mask_capture_thumbnail(thumbnail);
    mask_capture_preview(preview);
    image_setup_descriptors(image, source, thumbnail, main, preview, scale, order, flags, kind, initialize);
}
FM_HOOK_CALL(record_prepare_capture_compression, image_setup_descriptors, 1, desqueeze_setup_descriptors);
FM_HOOK_CALL(record_prepare_direct_capture_compression, image_setup_descriptors, 1, desqueeze_setup_descriptors);
FM_HOOK_CALL(record_prepare_capture_compression, dispatch_wait_current_all, 1, release_canvas_after_wait);

/* MPF capture uses a different stock initializer with the same inputs. */
void desqueeze_initialize_stream(struct stream_image *image, unsigned int source,
    const struct stream_image_owner *owner, const void *thumbnail,
    const void *primary, const void *secondary, int scale, int order, int flags, int kind)
{
    struct image_input crop[2], expand[2];
    struct current_resize_packet crop_packet[2], expand_packet[2];
    struct FM_PictureAspect aspect = FM_PictureShape_aspect();
    unsigned int ratio = FM_CaptureFormats_geometry().desqueeze;
    const struct image_input *main = shape_input(primary, &crop[0], &crop_packet[0], &crop_distortion[0], &expand[0], &expand_packet[0], aspect, ratio);
    const struct image_input *preview = shape_input(secondary, &crop[1], &crop_packet[1], &crop_distortion[1], &expand[1], &expand_packet[1], aspect, ratio);
    main = compose_primary(main);
    mask_capture_thumbnail(thumbnail);
    mask_capture_preview(preview);
    stream_initialize_image(image, source, owner, thumbnail, main, preview, scale, order, flags, kind);
}
FM_HOOK_CALL(record_prepare_capture_compression, stream_initialize_image, 1, desqueeze_initialize_stream);
FM_HOOK_CALL(record_prepare_direct_capture_compression, stream_initialize_image, 1, desqueeze_initialize_stream);
