/* Contrast AF at stock call boundaries. No lens commands or motor policy. */
#include "api.h"
#include "x70mod.h"
#include "x70_af_stock.h"
#include "fm_event.h"
#include "../../include/fm_focus_scan.h"

/* ABI views: sample_state.h, capture_statistics_readers.h and
 * s5_4_contrast_scan.h. The word planes (not auxiliary planes) are contrast. */
struct af_stat_pair { unsigned int first, second; };
struct af_stat_slot {
    unsigned short index; short position;
    const unsigned char *bank;
    struct af_stat_pair timing, geometry, auxiliary, secondary;
    unsigned int status, ready;
};
struct CaptureStatisticsWordPlanes { unsigned int first[8][8], second[8][8]; };
struct CaptureSampleStatisticsRequest {
    unsigned short index; short lens_position;
    unsigned int (*contrast)[8][8];
    struct CaptureStatisticsWordPlanes *words;
    unsigned int *scaled;
    struct CaptureStatisticsHalfPlanes *halves;
    struct CaptureStatisticsWordPlanes *paired;
    struct af_stat_pair timing, geometry, secondary, auxiliary;
    unsigned char status, padding[3];
};
struct af_capture_view { union {
    struct { unsigned char pad[0x34c]; struct af_stat_slot slots[2]; };
    struct { unsigned char pad_window[0x3ae]; unsigned char width, height; };
}; };
extern struct af_capture_view capture_sample_state;
struct af_scan_view { union {
    struct { unsigned char pad[0x20]; unsigned char *configuration, *calibration;
        struct s54_contrast_scan_plan_prefix *plan; };
}; };
extern struct af_scan_view s54_contrast_scan_state;
struct af_status_view { unsigned char pad[0x68]; unsigned char mask[64]; };
extern struct af_status_view sample_status_state;

FM_NOTICE_EVENT_DEFINE(FM_FocusScanReset);
FM_NOTICE_EVENT_DEFINE(FM_FocusScanPlanned);
FM_EVENT_DEFINE(FM_FocusScanSampled);
FM_EVENT_DEFINE(FM_FocusScanStopAsked);
FM_EVENT_DEFINE(FM_FocusScanFitStarting);
FM_EVENT_DEFINE(FM_FocusScanFitted);
FM_EVENT_DEFINE(FM_FocusScanReporting);
FM_NOTICE_EVENT_DEFINE(FM_FocusScanReported);

/* Parent start runs for both direct contrast and the PDAF child. The PDAF
 * result hook alone cannot clear a previous contrast-only press. */
void FM_FocusExr2_scanReset(void)
{
    FM_FocusScanReset_emit();
    s54_refresh_item_if_pending();
}

void FM_FocusScan_plan(struct FM_FocusScanPlan *plan)
{
    plan->idle = s54_contrast_scan_plan_work.status == 3;
    plan->start = s54_contrast_scan_plan_work.start_pulses;
    plan->end = s54_contrast_scan_plan_work.end_pulses;
}

void FM_FocusScan_setRange(int start, int end)
{
    s54_contrast_scan_plan_work.start_pulses = start;
    s54_contrast_scan_plan_work.end_pulses = end;
}

void FM_FocusScan_setDescending(int descending)
{
    s54_contrast_scan_plan_work.scan_direction = descending;
}

int FM_FocusExr2_scanPlan(struct s54_contrast_scan_plan *context,
                          struct s54_contrast_scan_plan *output)
{
    int result = s54_build_s1_contrast_scan_plan(context, output);
    FM_FocusScanPlanned_emit();
    return result;
}

int FM_FocusExr2_scanSample(struct CaptureSampleStatisticsRequest *request)
{
    int result = capture_sample_read_statistics(request);
    int index;
    unsigned char in_area[FM_FOCUS_SCAN_CELLS * FM_FOCUS_SCAN_CELLS];
    struct FM_FocusScanSampled sample;
    struct af_stat_slot *slot;
    if (!result || !request->words) return result;
    slot = capture_sample_state.slots;
    if (slot[0].index != request->index) ++slot;
    if (slot->index != request->index || !slot->bank) return result;
    sample.position = request->lens_position;
    sample.width = capture_sample_state.width; sample.height = capture_sample_state.height;
    if (sample.width > FM_FOCUS_SCAN_CELLS) sample.width = FM_FOCUS_SCAN_CELLS;
    if (sample.height > FM_FOCUS_SCAN_CELLS) sample.height = FM_FOCUS_SCAN_CELLS;
    sample.first = request->words->first;
    sample.energy = request->words->second;
    for (index = 0; index < FM_FOCUS_SCAN_CELLS * FM_FOCUS_SCAN_CELLS; ++index)
        in_area[index] = (sample_status_state.mask[index] & 4) != 0;
    sample.in_area = in_area;
    /* 0x25b0 is the calibrated Y/2 histogram in this very exposure slot. */
    sample.luma = (const unsigned int *)(slot->bank + 0x25b0);
    FM_FocusScanSampled_emit(&sample);
    return result;
}

int FM_FocusExr2_scanStop(void)
{
    int stop = s54_s1_contrast_scan_should_stop();
    struct FM_FocusScanStopAsked asked = {&stop};
    FM_FocusScanStopAsked_emit(&asked);
    return stop;
}

void FM_FocusExr2_scanReport(const struct s54_s1_focus_result_packet *request)
{
    unsigned char *record = (unsigned char *)request;
    struct FM_FocusScanAnswer answer = {FM_FOCUS_REPORT_STOCK, 0, 0, 0};
    struct FM_FocusScanReporting reporting = {&answer};
    int position, protect;
    FM_FocusScanReporting_emit(&reporting);
    if (answer.report != FM_FOCUS_REPORT_STOCK) {
        protect = answer.report == FM_FOCUS_REPORT_MEASURED;
        position = configuration_keep_word(answer.position, protect ? answer.target_frame :
            *(const int *)(s54_contrast_scan_state.configuration + 0x2f8), 0);
        *(int *)(record + 4) = 1;
        *(int *)(record + 8) = 0;
        *(short *)(record + 0xc) = position;
        if (protect) *(int *)(record + 0x18) = answer.frame;
        if (record[0x200]) {
            *(short *)(record + 0x204) = position;
            *(short *)(record + 0x20c) = position;
            if (protect) {
                *(int *)(record + 0x208) = answer.frame;
                *(int *)(record + 0x210) = answer.frame;
            }
        }
    }
    s54_commit_s1_focus_result(request);
    FM_FocusScanReported_emit();
}

static void fitted(const unsigned int *measurement)
{
    unsigned int result[0x128/4], i;
    int position = 0, answered = 0;
    struct FM_FocusScanFitted fit = {
        measurement[0], measurement[2], 49, *(const short *)((const unsigned char *)measurement + 4),
        &position, &answered,
    };
    FM_FocusScanFitted_emit(&fit);
    if (answered) {
        /* The stock callback copies this exact 0x128-byte record to plan+ec.
         * Retain its selected point and all geometry/curve metadata. Stock
         * separately maps an invalid point to its no-selection sentinel; a
         * valid scalar fit does not require inventing a valid grid point.
         * Publish
         * the confirmed target before stock decides whether another scan is
         * needed, rather than losing the fit in the next plan's reset. */
        for (i = 0; i < sizeof result/sizeof result[0]; ++i) result[i] = measurement[i];
        result[0] = 0;
        *(short *)((unsigned char *)result + 4) = position;
        s54_apply_s1_contrast_measurement(result);
    } else s54_apply_s1_contrast_measurement(measurement);
}

int FM_FocusExr2_scanFit(unsigned int callback, const void *input)
{
    int hear = 0;
    struct FM_FocusScanFitStarting starting = {
        callback == (unsigned int)&s54_apply_s1_contrast_measurement, &hear,
    };
    FM_FocusScanFitStarting_emit(&starting);
    if (starting.is_scan && hear) callback = (unsigned int)&fitted;
    return s54u_post_selection_payload(callback, input);
}

FM_HOOK_BL((unsigned int)&s53cx_payload_begin_mapper + 0x10, FM_FocusExr2_scanReset);
/* Replaces the call and retains the stock callee ABI. */
FM_HOOK_BL((unsigned int)&s54_prepare_s1_contrast_scan_plan + 0x24, FM_FocusExr2_scanPlan);
FM_HOOK_BL((unsigned int)&capture_apply_sample_request + 8, FM_FocusExr2_scanSample);
FM_HOOK_BL((unsigned int)&s53c_s1_aux_continue_scan + 8, FM_FocusExr2_scanStop);
FM_HOOK_BL((unsigned int)&s54_build_display_selection_packet + 0xdf8, FM_FocusExr2_scanReport);
FM_HOOK_BL((unsigned int)&s54_publish_s1_contrast_focus_result + 0x14c, FM_FocusExr2_scanReport);
FM_HOOK_BL((unsigned int)&s54_publish_s1_sweep_trajectory + 0x24c, FM_FocusExr2_scanFit);
