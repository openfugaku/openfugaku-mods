/* EXR II: fill the composed canvas, place the shaped
 * photograph in it, and hand stock a Resize packet over the result. The
 * shaped-capture library calls compose after its crop and desqueeze work, from
 * the same task and in the same phase as its thumbnail canvas. */
#include "../../include/fm_picture_canvas.h"
#include "fm_exr2_canvas.h"
#include "matte.h"
#include "api.h"
#include "fm_event.h"
#include "media/image_work.h"
#include "media/exif_tables.h"
#include "media/tiff_values.h"
#include "media/format_tables.h"
#include "capture/frame/current_frame_processing_requests.h"
#include "capture/frame/record_stage_completion.h"
#include "x70_record_plane_pool.h"
#include "x70_record_metadata.h"
#include "fm_caches.h"
#include "fm_still_run_events.h"
#include "imaging/engine/image_engine_state.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"
#include "gen/picture_shape_exr2_canvas_target.generated.h"

extern int image_warp_initialize(void);
extern void image_warp_configure(const struct ImageWarpConfiguration *configuration);
extern void image_warp_start(void);
extern int image_warp_cancel(void);
extern int image_warp_release(void);

/* The recording stage-completion block is stock data, not a symbol every
 * body's map locates. record_stage_completions.handle_10 is the fifth int
 * (handle_0, handle_4, unknown_8, handle_c, handle_10). The body's target
 * names the block and the notification entry that posts the warp engine's
 * completion to that handle. */
#define COMPLETION_HANDLE_SLOT 4u
static volatile int *completion_handles(void)
{
    return (volatile int *)PICTURE_SHAPE_EXR2_CANVAS_MATTE_COMPLETION_HANDLES;
}
#define COMPLETION_NOTIFY ((void (*)(void))PICTURE_SHAPE_EXR2_CANVAS_MATTE_COMPLETION_NOTIFY)

struct matte_plane {
    struct x70_record_plane_pool pool;
    struct matte_geometry geometry;
    unsigned int active;
};

static struct matte_plane plane;

/* Set while the capture whose metadata stock is about to build used a
 * composed canvas. The next compose starts by clearing it, so a shot that
 * MATTE passes through cannot inherit the previous canvas's Exif size. */
static unsigned int metadata_pending, metadata_registered;

unsigned int Matte_shots, Matte_lastStatus, Matte_lastWidth, Matte_lastHeight;
unsigned int Matte_composeCalls, Matte_skipStatus;

static void release_canvas(void)
{
    if (!plane.active) return;
    plane.active = 0;
    (void)x70_record_plane_pool_release(&plane.pool);
}

static int reserve_canvas(unsigned int bytes)
{
    /* Group 21's exposure slots are capture-critical, and the raw/main YC
     * pools hold the developed frame this encode reads. Take only group 34's
     * JPEG slices for the composed canvas. */
    /* The limits are addresses, not the canvas byte ceiling: group 34's
     * slices begin above 0x12000000, inside the EXR II DRAM aperture. */
    const struct x70_record_memory_limits limits = {0x08000000u, 0x20000000u, 0, 0};
    const unsigned int slices_only[3] = {0, 0, 0};
    int status = x70_record_plane_pool_reserve_budget(&plane.pool, 1, bytes, &limits, slices_only);
    if (status) return status;
    plane.active = 1;
    return 0;
}

/* Packed Y0 Y1 Cb Cr, as image_warp and channel 8 read a plane. The UI task
 * writes through the cached alias; the encoder reads the cleaned canvas. */
static void fill_canvas(const struct matte_geometry *g, struct matte_rgb color)
{
    unsigned char *cached = (unsigned char *)plane.pool.planes[0].address;
    matte_fill(cached, g->stride, g->height, color);
}

/* The encoder samples `input` through its Resize packet, not through
 * `input->data`: the developed plane can carry a wider row pitch than the
 * image. The packet's source window is the photograph after crop,
 * desqueeze and teleconversion; keep it and describe the canvas as the
 * engine's destination. */
static int photograph_packet(const struct image_input *input, struct current_resize_packet *packet)
{
    unsigned int unit;
    if (!input || !packet) return 0;
    if (input->first) {
        *packet = *(const struct current_resize_packet *)input->first;
    } else {
        unsigned int pitch;
        if (!input->data || input->width > 0x7fffu || !input->height) return 0;
        pitch = input->width + input->unknown_04;
        *packet = (struct current_resize_packet){
            .mode = 0,
            .shift = 0,
            .scale_x = 4096,
            .scale_y = 4096,
            .source_address = (unsigned int)input->data,
            .source_half_stride = pitch,
            .source_width = input->width,
            .source_height = input->height,
            .source_max_x = input->width - 1,
            .source_max_y = input->height - 1
        };
    }
    /* stock image_warp_build_parameters requires an aligned source address,
     * an eight-pixel row pitch and a two-bit source decimation. */
    unit = 1u << (packet->shift & 0xffu);
    if (!packet->source_address || (packet->source_address & 15u) ||
        !packet->source_width || packet->source_width > 0x7fffu ||
        !packet->source_height || packet->source_height > 0x7fffu ||
        packet->source_half_stride < ((packet->source_width + 7u) & ~7u) ||
        (packet->source_half_stride & 7u) || packet->source_half_stride > 0x7fffu ||
        (packet->shift & 0xffu) > 2 ||
        ((packet->source_max_x || packet->source_max_y) &&
         (packet->source_max_x + unit < packet->source_width ||
          packet->source_max_y + unit < packet->source_height))) return 0;
    return 1;
}

/* The stock resize engine samples the photograph's Resize window and writes
 * it into the centered inset at the canvas stride, then the encoder reads
 * the canvas. The engine owns every geometry case: a unity copy, an added
 * aspect's crop, a native aspect's window, desqueeze and the digital
 * teleconverter. */
static int render_photograph(const struct image_input *input, const struct matte_geometry *g,
                             unsigned char *canvas)
{
    struct current_resize_packet warp;
    unsigned int events = 0;
    unsigned int destination, shift, maximum_scale;
    if (!photograph_packet(input, &warp)) return 0;
    destination = (unsigned int)(canvas + (unsigned long long)g->top * g->stride +
                                 (unsigned long long)g->left * 2u);
    if ((destination & 15u) || (g->width & 7u) || g->width > 0x7fffu ||
        g->content_width > g->width || g->content_height > g->height ||
        !g->content_width || !g->content_height ||
        !input->width || !input->height) return 0;
    /* Map the shaped photograph's Resize window onto its inset. The stock
     * packet's scale describes source to input width; keep that step and
     * shorten the destination span by the fit's factor. */
    shift = warp.shift & 0xffu;
    warp.scale_x = (unsigned int)(((unsigned long long)warp.scale_x * (input->width - 1)) /
                                  (g->content_width - 1));
    warp.scale_y = (unsigned int)(((unsigned long long)warp.scale_y * (input->height - 1)) /
                                  (g->content_height - 1));
    maximum_scale = (warp.source_max_x >> shift) * 4096u / (g->content_width - 1);
    if (warp.scale_x > maximum_scale) warp.scale_x = maximum_scale;
    maximum_scale = (warp.source_max_y >> shift) * 4096u / (g->content_height - 1);
    if (warp.scale_y > maximum_scale) warp.scale_y = maximum_scale;
    warp.mode = 0;
    warp.margin_x = warp.margin_y = 0;
    warp.destination_address = destination;
    warp.destination_half_stride = g->width;
    warp.destination_width = g->content_width;
    warp.destination_height = g->content_height;
    warp.destination_max_x = g->content_width - 1;
    warp.destination_max_y = g->content_height - 1;
    warp.completion = COMPLETION_NOTIFY;
    image_warp_initialize();
    image_warp_configure((const struct ImageWarpConfiguration *)&warp);
    completion_handles()[COMPLETION_HANDLE_SLOT] = dispatch_current_task();
    image_warp_start();
    (void)dispatch_wait_current_all(0x10, &events, ~0u);
    completion_handles()[COMPLETION_HANDLE_SLOT] = 0;
    image_warp_cancel();
    image_warp_release();
    return (events & 0x20) == 0;
}

/* The stock Exif writer fills the common metadata from the capture geometry;
 * shaped-capture then narrows or widens those dimensions to the photograph.
 * A composed canvas is larger than either, so the adapter registered after
 * boot rewrites the same ExifImageWidth/ExifImageHeight rows to its size. */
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

static void matte_metadata(const struct x70_record_metadata *event)
{
    unsigned int *width, *height;
    if (!metadata_pending || !event || !event->common) return;
    width = exif_dimension((unsigned char *)event->common, 0xa002);
    height = exif_dimension((unsigned char *)event->common, 0xa003);
    if (!width || !height) return;
    *width = Matte_lastWidth;
    *height = Matte_lastHeight;
}

static struct x70_record_metadata_observer metadata_observer = {.completed = matte_metadata};

/* Registered from the first compose, after shaped-capture's boot observer,
 * so the canvas's dimensions are the last word on a composed shot. */
static void observe_metadata(void)
{
    if (metadata_registered) return;
    metadata_registered = x70_record_metadata_observe(&metadata_observer) == 0;
}

static FM_PictureCanvasPlan owner;
void FM_PictureShape_setCanvas(FM_PictureCanvasPlan plan) { owner = plan; }

unsigned int FM_PictureShape_imageSize(void)
{
    const int size = FM_UI_INPUT(ea_pixel);
    return size < 0 || size > 2 ? 0u : (unsigned int)size;
}

int FM_Exr2Canvas_compose(const struct image_input *primary, struct image_input *adjusted,
                          struct current_resize_packet *packet)
{
    struct FM_PictureCanvas composed;
    unsigned char *canvas;
    int status;
    metadata_pending = 0;
    observe_metadata();
    ++Matte_composeCalls;
    if (!primary || !adjusted || !packet || !primary->data || primary->width < 16 ||
        primary->height < 8) {
        Matte_skipStatus = 1;
        return 0;
    }
    if (!owner || !owner(primary->width, primary->height, &composed)) {
        Matte_skipStatus = 0x20000u;
        return 0;
    }
    release_canvas();
    plane.geometry = composed.geometry;
    status = reserve_canvas(plane.geometry.bytes);
    if (status) {
        Matte_skipStatus = 0x50000u | ((unsigned int)status & 0xfffu);
        return 0;
    }
    canvas = (unsigned char *)plane.pool.planes[0].address;
    fill_canvas(&plane.geometry, composed.color);
    /* Publish the matte and drop the cached lines before the engine writes
     * the photograph through DMA. In whole lines: the canvas is whole stock
     * JPEG slices (line-sized, from a slice's start), all of them ours. */
    FM_Caches_transfer(canvas, (plane.geometry.bytes + 31u) & ~31u, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    if (!render_photograph(primary, &plane.geometry, canvas)) {
        release_canvas();
        Matte_skipStatus = 0x30000u;
        return 0;
    }
    /* The stock encoder reads this packet's source. Keep the output fields
     * the caller's allocation established and describe the canvas as the
     * whole source at unity, as shaped-capture's thumbnail packet does. */
    *packet = (struct current_resize_packet){
        .mode = 1,
        .scale_x = 4096,
        .scale_y = 4096,
        .source_address = (unsigned int)canvas,
        .source_half_stride = plane.geometry.width,
        .source_width = plane.geometry.width,
        .source_height = plane.geometry.height,
        .source_max_x = plane.geometry.width - 1,
        .source_max_y = plane.geometry.height - 1,
        .destination_half_stride = plane.geometry.width,
        .destination_width = plane.geometry.width,
        .destination_height = plane.geometry.height,
        .destination_max_x = plane.geometry.width - 1,
        .destination_max_y = plane.geometry.height - 1
    };
    *adjusted = *primary;
    adjusted->width = plane.geometry.width;
    adjusted->unknown_04 = 0;
    adjusted->height = plane.geometry.height;
    adjusted->data = canvas;
    adjusted->first = (unsigned int)packet;
    ++Matte_shots;
    metadata_pending = 1;
    Matte_lastStatus = 0;
    Matte_lastWidth = plane.geometry.width;
    Matte_lastHeight = plane.geometry.height;
    return 1;
}

/* The encoder's source is the canvas once a shot is composed: the passes that run at the encode's begin draw on
 * the photograph inside it, and the border stays solid. */
static void composed_picture(const struct FM_StillComposedAsked *asked)
{
    const struct matte_geometry *g = &plane.geometry;
    const unsigned int canvas = (unsigned int)plane.pool.planes[0].address;
    if (!plane.active || !metadata_pending ||
        ((unsigned int)asked->source & ~PICTURE_SHAPE_EXR2_CANVAS_UNCACHED_ALIAS) != (canvas & ~PICTURE_SHAPE_EXR2_CANVAS_UNCACHED_ALIAS))
        return;
    asked->picture->pixels = (void *)(canvas + g->top * g->stride + g->left * 2u);
    asked->picture->width = g->content_width;
    asked->picture->height = g->content_height;
    asked->picture->pitch = g->stride;
    *asked->answered = true;
}
FM_ON(FM_StillComposedAsked, composed_picture);

void FM_Exr2Canvas_finish(void) { release_canvas(); }
