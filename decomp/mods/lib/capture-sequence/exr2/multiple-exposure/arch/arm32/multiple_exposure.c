/* Stock's MULTIPLE EXPOSURE on the X-E2S 1.11, after the newer bodies
 * (multiple-exposure-control/NOTES.md has the addresses and the hardware law).
 *
 * Stock stage 0x68 merges the frames with record_merge_overlapping_stage_images:
 * one signed Q8 mode-7 geometry job, weights 128/128, which is AVERAGE. The
 * other blends replace that job with a CPU pass over each pair of packed
 * Y0 Y1 Cb Cr pixels (lib/exposure-blend).
 *
 * Stock asks for another frame only while the UI's field_e268 is clear, so the
 * flag stays clear until the next frame is the last allowed one. Each further
 * frame is merged with the retained plane (frame 1's), and AVERAGE weighs
 * frame k by 1/k. The blend is written where stock writes its own, over the
 * new frame, and is copied to the retained plane only when MENU/OK takes the
 * next frame, so LEFT (RETRY) on any review retakes the last frame against
 * the blend before it, as on the X100VI. */
#include "x70mod.h"
#include "fm_caches.h"
#include "fm_cache_copy.h"
#include "fm_exposure_blend.h"
#include "capture/reccont/record_image_options.h"
#include "../../../../include/fm_multiple_exposure.h"

#define SETTING_DRIVE 0x265          /* DRIVE; 15 is ADV. */
#define SETTING_ADV_MODE 0x272       /* UI_SETP_ADV_MODE */
#define ADV_MULTIPLE_EXPOSURE 1
#define DRIVE_ADV 15

struct stage_state;
struct geometry_request {
    unsigned int operation, source, unused;
    const unsigned int *coefficients;
    unsigned int reserved[3];
};
extern int record_current_process_geometry(struct stage_state *stage,
    const struct geometry_request *request, const struct record_image_description *const *images,
    unsigned int count, struct record_image_description *output);
extern int record_merge_overlapping_stage_images(struct stage_state *stage,
    const struct record_image_description *const *images, unsigned int count,
    struct record_image_description *output);
extern int rec_process_stage_68(void *context);
extern int ui_setting_get_current_profile_value_forward(int setting, int image);
extern void ui_frame_set_field_e268(unsigned char value);
extern void ui_handle_record_policy0_transition_event(int event);
extern void ui_reset_record_frame_status(void);
extern void ui_request_execution_73_with_value(int request);
extern int ui_u_route_record_execution115_option_status(void);

static FM_MultipleExposureChoice choose_query;
static int most;

static bool chosen(enum FM_ExposureBlend *blend) { return choose_query && choose_query(blend); }

/* Every blend is written over the new frame, the second image, as stock
 * writes its own: the retained plane keeps the blend before it until
 * MENU/OK commits this one (NOTES.md). The stage takes the returned
 * descriptor as its output. */
static struct record_image_description in_place(const struct record_image_description *const *images,
                                                const struct record_image_description *output)
{
    struct record_image_description result = *output;
    result.address = images[1]->address;
    result.stride = images[1]->stride;
    result.width = images[1]->width;
    result.height = images[1]->height;
    result.value_8 = (int)(result.stride * (unsigned int)result.height);
    return result;
}

/* Pairs of packed Y0 Y1 Cb Cr pixels, written over the new frame's pair
 * after both are read. The descriptor's width is in bytes (NOTES.md). */
static int pairs(const struct record_image_description *const *images,
                 struct record_image_description *output, enum FM_ExposureBlend blend)
{
    struct record_image_description result = in_place(images, output);
    const unsigned int bytes = result.stride * (unsigned int)result.height;
    unsigned int row;
    /* Both frames, by line: the new frame (also the output) is rewritten
     * below, the old one only read. */
    FM_Caches_transferEnclosing((const void *)images[0]->address, bytes,
                                FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transferEnclosing((const void *)result.address, bytes,
                                FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    for (row = 0; row < (unsigned int)result.height; ++row)
        FM_ExposureBlend_row(blend, (const uint32_t *)(images[0]->address + row * result.stride),
                             (const uint32_t *)(images[1]->address + row * result.stride),
                             (uint32_t *)(result.address + row * result.stride), result.width / 4);
    FM_Caches_transferEnclosing((const void *)result.address, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
    *output = result;
    return 1;
}

static struct FM_ExposureSeries series;
/* Where MENU/OK copies the blend on review from and to. */
static struct { unsigned int from, to, bytes; } pending;

static int average(struct stage_state *stage, const struct record_image_description *const *images,
                   struct record_image_description *output, int frame)
{
    struct record_image_description result = in_place(images, output);
    const struct record_image_description *operands[5] = {images[0], images[1], 0, 0, 0};
    const unsigned int weight = FM_ExposureBlend_averageWeight(frame);
    unsigned int weights[4] = {256 - weight, weight, 0, 0};
    struct geometry_request request = {7, 0, 0, weights, {0, 0, 0}};
    record_current_process_geometry(stage, &request, operands, 2, &result);
    *output = result;
    return 1;
}

static int merge(struct stage_state *stage, const struct record_image_description *const *images,
                 unsigned int count, struct record_image_description *output)
{
    enum FM_ExposureBlend blend;
    int frame;
    if (count != 2 || !chosen(&blend) || images[0]->stride != images[1]->stride)
        return record_merge_overlapping_stage_images(stage, images, count, output);
    frame = FM_ExposureSeries_frame(&series);
    if (!(blend == FM_ExposureBlend_AVERAGE ? average(stage, images, output, frame) : pairs(images, output, blend)))
        return record_merge_overlapping_stage_images(stage, images, count, output);
    pending.from = images[1]->address;
    pending.to = images[0]->address;
    pending.bytes = images[1]->stride * (unsigned int)images[1]->height;
    series.reviewed = frame;
    return 1;
}
FM_HOOK_CALL(rec_process_stage_68, record_merge_overlapping_stage_images, 1, merge);

/* LEFT on a review page: stock retakes only the second frame (0x102 while
 * the flag is set) and otherwise discards (0x103). With a blend on review,
 * retake its last frame instead. */
static void retry(int request)
{
    enum FM_ExposureBlend blend;
    if (chosen(&blend) && FM_ExposureSeries_retake(&series)) request = 0x102;
    ui_request_execution_73_with_value(request);
}
FM_HOOK_CALL(ui_u_route_record_execution115_option_status, ui_request_execution_73_with_value, 1, retry);

/* Event 0x816 after 0x102, the request for another frame: call 1 sets the
 * flag that makes the next MENU/OK save; call 2 clears it after the save.
 * After MENU/OK the blend on review joins the retained plane; after RETRY
 * the plane keeps the blend before it. */
static void last_frame_next(unsigned char value)
{
    enum FM_ExposureBlend blend;
    if (chosen(&blend)) {
        if (FM_ExposureSeries_retains(&series)) {
            FM_Caches_transferEnclosing((const void *)pending.from, pending.bytes,
                                        FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
            FM_Caches_transferEnclosing((const void *)pending.to, pending.bytes,
                                        FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
            FM_cacheCopyLines((void *)pending.to, (const void *)pending.from, pending.bytes);
            FM_Caches_transferEnclosing((const void *)pending.to, pending.bytes,
                                        FM_CACHES_CLEAN, FM_CACHES_NONE);
        }
        if (FM_ExposureSeries_next(&series, most)) value = 0;
    }
    ui_frame_set_field_e268(value);
}
FM_HOOK_CALL(ui_handle_record_policy0_transition_event, ui_frame_set_field_e268, 1, last_frame_next);

static void sequence_done(unsigned char value)
{
    FM_ExposureSeries_end(&series);
    ui_frame_set_field_e268(value);
}
FM_HOOK_CALL(ui_handle_record_policy0_transition_event, ui_frame_set_field_e268, 2, sequence_done);
FM_HOOK_CALL(ui_reset_record_frame_status, ui_frame_set_field_e268, 1, sequence_done);

bool FM_CaptureSequence_multipleExposureDrive(void)
{
    return ui_setting_get_current_profile_value_forward(SETTING_DRIVE, 0) == DRIVE_ADV &&
        ui_setting_get_current_profile_value_forward(SETTING_ADV_MODE, 0) == ADV_MULTIPLE_EXPOSURE;
}

/* Stock draws the review before frame 2 onward is merged, so the frame is
 * counted from the frames accepted, not the merge. */
int FM_CaptureSequence_multipleExposureFrame(void)
{
    return FM_CaptureSequence_multipleExposureDrive() ? series.accepted + 1 : 0;
}

void FM_CaptureSequence_multipleExposure(FM_MultipleExposureChoice choose, int most_frames)
{
    most = most_frames;
    choose_query = choose;
}
