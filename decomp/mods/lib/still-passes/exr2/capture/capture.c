#include "x70mod.h"
#include "capture/reccont/record_image_options.h"
#include "capture/reccont/record_stage_configuration.h"
#include "fm_camera_state.h"
#include "fm_raw_conversion.h"
#include "media/image_async.h"
#include "imaging/pipeline/image_pipeline.h"
#include "ui/record/ui_input_settings.h"
#include "target/fm_picture_metadata_provider.h"
#include "../include/x70_still_passes.h"
#include "x70_record_frame_sink.h"
#include "x70_record_metadata.h"
#include "../include/still_capture.h"
#include "gen/still_passes_exr2_capture_target.generated.h"

#define UNCACHED STILL_PASSES_EXR2_CAPTURE_UNCACHED_ALIAS
#define CAPTURES 16

/* A stage can prepare several derivatives from the same native plane.
 * Keep the receipt until the stock capture slot is successfully released. */
static struct capture {
    const struct stage_state *stage;
    unsigned int address, end, pitch, flags;
    const void *maker_source;
    FM_PictureValues metadata;
} captures[CAPTURES];
static struct {
    uint32_t awaiting_revision;
    FM_PictureOutputRequests requests;
    const struct stage_state *stage;
    const void *maker_source;
    FM_PictureValues metadata;
} conversion;

static struct capture *find_capture(const struct stage_state *stage)
{
    unsigned int i;
    for (i = 0; i < CAPTURES; ++i)
        if (captures[i].stage == stage)
            return &captures[i];
    return 0;
}

static void retire_capture(struct capture *capture)
{
    FM_PictureMetadata_retireOutput(capture->maker_source, &capture->metadata);
    capture->maker_source = 0;
    capture->stage = 0;
}

static void bind_capture_metadata(const struct x70_record_metadata *event)
{
    const struct record_stage_configuration_view *stage =
        (const struct record_stage_configuration_view *)event->stage;
    FM_StillCaptureMakerFlags = 0;
    if (stage->mode_78 == 9) {
        /* The vendor block belongs to this output's image_work. The stock
         * primary start and completion use that same image's request. */
        const struct image_work *image = (const void *)((const char *)event->vendor -
                                  offsetof(struct image_work, metadata_91c));
        const void *request = image->primary_54;
        FM_PictureOutputKey key = {conversion.awaiting_revision, request};
        if (key.revision && !conversion.requests.claimed.request) {
            conversion.requests.pending = key;
            conversion.awaiting_revision = 0;
            if (FM_PictureMetadata_claimOutput(&conversion.requests, key, FM_PictureMetadata_sourceRevision()))
                conversion.stage = event->stage;
            else
                conversion.requests.pending = (FM_PictureOutputKey){0};
        }
        if (conversion.requests.claimed.request != request || conversion.stage != event->stage)
            return;
        if (conversion.maker_source != event->vendor)
            FM_PictureMetadata_retireOutput(conversion.maker_source, &conversion.metadata);
        conversion.maker_source = event->vendor;
        FM_PictureMetadata_bindOutput(event->vendor, &conversion.metadata);
        return;
    }
    struct capture *capture = find_capture(event->stage);
    if (capture)
        FM_StillCaptureMakerFlags = capture->flags;
    if (!capture || (capture->flags & FM_STILL_CAPTURE_WITHHELD))
        return;
    if (capture->maker_source != event->vendor)
        FM_PictureMetadata_retireOutput(capture->maker_source, &capture->metadata);
    /* The image-work vendor block is passed unchanged to the MakerNote
     * writer by both image_build_raw_header and image_relocate_jpeg_payload. */
    capture->maker_source = event->vendor;
    FM_PictureMetadata_bindOutput(event->vendor, &capture->metadata);
}

bool FM_StillCaptureIsConversion(const struct metadata_request *request)
{
    return request && conversion.requests.claimed.request == request;
}

void FM_StillCaptureFinishConversion(const struct metadata_request *request)
{
    if (!FM_StillCaptureIsConversion(request))
        return;
    FM_PictureMetadata_retireOutput(conversion.maker_source, &conversion.metadata);
    conversion.maker_source = 0;
    conversion.stage = 0;
    conversion.requests.claimed = (FM_PictureOutputKey){0};
}

void FM_StillCaptureStartConversion(void)
{
    uint32_t revision = FM_PictureMetadata_sourceRevision();
    if (!revision || conversion.requests.claimed.request)
        return;

    /* Stock is accepting the conversion settings now. The record task
     * supplies the primary request later, when it prepares the output. */
    conversion.metadata.count = 0;
    FM_StillSnapshotConversion(&conversion.metadata);
    conversion.awaiting_revision = revision;
}

static void capture_source_invalidated(const struct FM_RawConversionInvalidated *event)
{
    conversion.awaiting_revision = 0;
    FM_PictureMetadata_invalidatedOutput(&conversion.requests, event->revision);
}
FM_ON(FM_RawConversionInvalidated, capture_source_invalidated);

extern int metadata_complete_request(struct metadata_request *request);
extern void metadata_async_completed(struct metadata_async_event *event);

static int complete_metadata_request(struct metadata_request *request)
{
    int result = metadata_complete_request(request);
    if (result != 1)
        FM_StillCaptureFinishConversion(request);
    return result;
}
FM_HOOK_CALL(metadata_async_completed, metadata_complete_request, 1, complete_metadata_request);

struct MessageRequest;
extern void message_request_unregister(struct MessageRequest *request);
extern void image_primary_completed(struct image_task *task);

static void complete_image_request(struct image_task *task)
{
    const struct image_task_owner *owner = task->owner_1c;
    /* Only primary dispatch or JPEG relocation can refuse the output here.
     * Mode 3 completes ancillary image work before the primary starts. */
    if (owner->mode_2c == 0 || owner->mode_2c == 1)
        FM_StillCaptureFinishConversion((const void *)owner->image_28->primary_54);
    message_request_unregister((struct MessageRequest *)task);
}
FM_HOOK_CALL(image_primary_completed, message_request_unregister, 1, complete_image_request);

X70_SHARED static struct x70_record_metadata_observer capture_metadata = {
    .completed = bind_capture_metadata,
};

static void enroll_capture_metadata(void)
{
    x70_record_metadata_observe(&capture_metadata);
}
FM_ON(FM_BootSettings, enroll_capture_metadata);

extern unsigned int record_stage_configuration_enabled(struct stage_state *state);
extern int record_stage_find_configuration_level(struct stage_state *state);
extern int record_stage_find_configuration_size(struct stage_state *state);
extern void image_pipeline_read_coefficients(int profile, int column, int row, int bank,
                                             struct image_pipeline_coefficients *output);

/* The bank of lens correction tables for the frame being saved. Two image modes have a bank of their own; in
 * image mode 1 a stage flag chooses between the first two. */
static int lens_table_bank(const struct record_stage_configuration_view *view)
{
    enum { IMAGE_MODE_FLAGGED = 1, IMAGE_MODE_BANK_1 = 25, IMAGE_MODE_BANK_2 = 26, STAGE_FLAG_BANK_1 = 1 << 10 };

    switch (view->image_mode_4b8) {
    case IMAGE_MODE_BANK_2:
        return 2;
    case IMAGE_MODE_FLAGGED:
        return view->flags_aac & STAGE_FLAG_BANK_1 ? 1 : 0;
    default:
        return view->image_mode_4b8 == IMAGE_MODE_BANK_1;
    }
}

/* The lens correction the JPEG's Resize will carry. The passes run before Resize builds its packet, so read the
 * calibration group stock reads for this stage: current_frame_requests attaches the record when
 * record_stage_configuration_enabled, and record_convert_capture_radial_geometry (0x01174e00) fills it with that
 * group's gains and samples (radial_geometry_choose_grid only validates them) and the packet's source limits,
 * whose center is the padded source's, centered on this plane. */
#define CAPTURE_CENTER_SLACK 16u
static const struct FM_warp_correction *capture_correction(struct stage_state *stage,
                                                           const struct x70_still_plane *plane,
                                                           struct FM_warp_correction *correction)
{
    const struct record_stage_configuration_view *view = (const struct record_stage_configuration_view *)stage;
    struct image_pipeline_coefficients group;
    if (!record_stage_configuration_enabled(stage))
        return 0;
    image_pipeline_read_coefficients(0, record_stage_find_configuration_level(stage),
                                     record_stage_find_configuration_size(stage), lens_table_bank(view), &group);
    FM_warp_correction_reset(correction, plane->width - 1, plane->height - 1, CAPTURE_CENTER_SLACK);
    FM_warp_correction_add(correction, (unsigned short)group.first, (unsigned short)group.second, group.values);
    return correction;
}

/* The smallest JPEG (S, 2496 of the plane's 4896 columns) samples the plane at a Q12 step under 8192, so a grid
 * cell of its destination covers fewer source pixels than STILL_WARP_REACH at that step. */
#define CAPTURE_STEP_LIMIT 8192u
#define RAW_JPEG 2 /* ui_input_settings.ccd_raw */

/* What is read of the plane after the passes: the JPEG's window through its lens correction. RAW+JPEG also encodes
 * the RAF's preview, which shaped-capture leaves stock (the whole 3:2 plane) and whose reads of a teleconverted
 * plane are not established: those keep the whole plane. */
static void keep_capture(struct stage_state *stage, struct x70_still_plane *plane)
{
    struct FM_warp_correction correction;
    const struct FM_warp_correction *lens;
    /* The window is the encoder's span rounded in (to even columns): two pixels more either way. */
    struct FM_warp_span x = {plane->window_x > 2 ? plane->window_x - 2 : 0, plane->window_x + plane->window_width + 2};
    struct FM_warp_span y = {plane->window_y > 2 ? plane->window_y - 2 : 0, plane->window_y + plane->window_height + 2};
    if (*(const int *)((const char *)&ui_input_settings + STILL_PASSES_EXR2_CAPTURE_STILL_CCD_RAW_OFFSET) == RAW_JPEG) {
        FM_StillKeepWhole(plane);
        return;
    }
    lens = capture_correction(stage, plane, &correction);
    FM_StillKeep(plane,
                 FM_warp_read_span(x, 0, lens, STILL_WARP_REACH(CAPTURE_STEP_LIMIT, 0), STILL_WARP_FOOTPRINT,
                                   plane->width),
                 FM_warp_read_span(y, 1, lens, STILL_WARP_REACH(CAPTURE_STEP_LIMIT, 0), STILL_WARP_FOOTPRINT,
                                   plane->height));
}

void FM_StillCapturePrepare(struct stage_state *stage, const struct record_image_description *image)
{
    const struct record_stage_configuration_view *geometry =
        (const struct record_stage_configuration_view *)stage;
    struct x70_still_plane plane = {0};
    struct capture *capture;
    unsigned int i, start, span, flags = FM_STILL_CAPTURE_PROCESSED;

    /* RAW CONVERSION reaches this frame-sink seam in playback, then
     * offers the same buffer at its dedicated unsynchronized JPEG begin.
     * That later seam owns the conversion settings and inverse warp. */
    if (FM_CameraState_mode() == FM_CAMERA_STATE_PLAYBACK)
        return;
    if (!stage || !image || image->mode != 0 || (image->address & 15) ||
        image->width < 640 * 2 || (image->width & 3) ||
        image->width > STILL_PASSES_EXR2_CAPTURE_STILL_PLANE_MAX_WIDTH * 2 ||
        image->height < 480 || image->height > STILL_PASSES_EXR2_CAPTURE_STILL_PLANE_MAX_HEIGHT ||
        image->stride < image->width || image->stride > STILL_PASSES_EXR2_CAPTURE_STILL_PLANE_MAX_PITCH)
        return;
    start = image->address & ~UNCACHED;
    span = (image->height - 1) * image->stride + image->width;
    if (!start || image->value_8 <= 0 || span > (unsigned int)image->value_8)
        return;
    capture = find_capture(stage);
    if (capture && capture->address == start && capture->pitch == image->stride)
        return;
    if (!capture) {
        capture = find_capture(0);
        if (!capture)
            return;
    }
    plane.address = image->address;
    plane.width = image->width / 2;
    plane.height = image->height;
    plane.pitch = image->stride;
    plane.window_width = plane.width;
    plane.window_height = plane.height;
    if ((image->flags & 0x04000000u) && geometry->mode_78 != 9) {
        int width = geometry->first_490;
        int height = geometry->second_494;
        if (geometry->geometry_mode_4f4 == 2 || geometry->geometry_mode_4f4 == 3) {
            width = geometry->first_460;
            height = geometry->second_464;
        }
        if (width >= 2 && (unsigned int)width < plane.width)
            plane.window_width = (unsigned int)width & ~1u;
        if (height > 0 && (unsigned int)height < plane.height)
            plane.window_height = height;
    }
    /* The teleconverter's crop is scaled up to the plane's size unless it is saved as it is. */
    unsigned int scale_x = plane.window_width * 4096u / plane.width;
    unsigned int scale_y = plane.window_height * 4096u / plane.height;
    plane.window_x = ((plane.width - plane.window_width + 1) / 2 + 1) & ~1u;
    plane.window_y = (plane.height - plane.window_height + 1) / 2;
    FM_StillRect saved = {0};
    bool answered = false, native_size = false;
    FM_StillSavedWindowAsked_emit(&(struct FM_StillSavedWindowAsked){
        plane.window_x, plane.window_y, plane.window_width, plane.window_height, &saved, &answered, &native_size});
    plane.saved_scale_q12 = native_size ? 4096u : scale_x > scale_y ? scale_x : scale_y;
    if (answered) {
        plane.window_x += saved.x;
        plane.window_y += saved.y;
        plane.window_width = saved.width;
        plane.window_height = saved.height;
    }
    keep_capture(stage, &plane);
    plane.capture_flags = &flags;
    plane.stage = stage;
    retire_capture(capture);
    capture->metadata.count = 0;
    plane.metadata = &capture->metadata;
    if (!FM_StillApplyBeforeResize(&plane))
        flags |= FM_STILL_CAPTURE_WITHHELD;
    FM_StillCaptureNoteAsked_emit(&(struct FM_StillCaptureNoteAsked){&flags});
    /* A reused allocation can no longer describe an earlier stage. */
    for (i = 0; i < CAPTURES; ++i)
        if (captures[i].stage && captures[i].address == start)
            retire_capture(&captures[i]);
    capture->address = start;
    capture->end = start + span;
    capture->pitch = image->stride;
    capture->flags = flags;
    capture->stage = stage;
}

void FM_StillCaptureRelease(const struct stage_state *stage)
{
    struct capture *capture = find_capture(stage);
    if (capture)
        retire_capture(capture);
}

void FM_StillCaptureSelectEncode(const struct stage_state *stage, const struct record_image_description *image)
{
    const struct capture *capture = stage && image ? find_capture(stage) : 0;
    unsigned int start = image ? image->address & ~UNCACHED : 0;
    FM_StillCaptureEncodingFlags = capture && capture->address <= start && start < capture->end &&
               image->stride == capture->pitch ? capture->flags : 0;
    __asm__ volatile("dmb" ::: "memory");
}
