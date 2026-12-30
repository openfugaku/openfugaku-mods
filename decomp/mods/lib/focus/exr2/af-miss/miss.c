/* Missing-target fallback supplies a pose to the existing S1 continuation.
 * Stock s54_drive_s1_target_with_backlash dispatches lens_control_send_420b:
 * nothing here builds a motor message or replaces its profile/closure. */
#include "api.h"
#include "x70mod.h"
#include "x70_af_stock.h"
#include "fm_event.h"
#include "../../include/fm_focus_miss.h"

int lens_control_query_117b4(void);
int profile_get_extension_word0(int item);

FM_EVENT_DEFINE(FM_FocusPressStarting);
FM_EVENT_DEFINE(FM_FocusMissed);
FM_EVENT_DEFINE(FM_FocusMissReported);
FM_EVENT_DEFINE(FM_FocusPressEnding);

int FM_FocusMiss_position(void) { return lens_control_query_117b4(); }
int FM_FocusMiss_frame(void) { return lens_control_lookup_mode_table_index(); }
int FM_FocusMiss_found(int item) { return profile_get_extension_word0(item) == 0; }

void FM_FocusExr2_pressStarting(int item)
{
    struct FM_FocusPressStarting press = {item};
    FM_FocusPressStarting_emit(&press);
    s54_prepare_s1_pdaf_eligibility(item);
}

int FM_FocusExr2_missed(void)
{
    int current = lens_control_query_117b4();
    int position = 0, frame = 0, answered = 0;
    struct FM_FocusMissed missed = {FM_FOCUS_NO_POSITION, &position, &frame, &answered};
    FM_FocusMissed_emit(&missed);
    if (!answered) return current;
    s54_s1_focus_drive.target.frame = frame;
    return position;
}

int FM_FocusExr2_missReported(void)
{
    int position = 0, answered = 0;
    struct FM_FocusMissReported reported = {&position, &answered};
    FM_FocusMissReported_emit(&reported);
    return answered ? position : lens_control_query_117b4();
}

void FM_FocusExr2_pressEnding(void)
{
    struct FM_FocusPressEnding press = {
        s54_s1_focus_drive.item,
        s54_s1_focus_drive.focus_complete == 1 &&
            s54_s1_focus_drive.iris_complete == 1 &&
            s54_s1_focus_drive.stage_complete == 1,
    };
    FM_FocusPressEnding_emit(&press);
    s54_clear_timing_flags();
}

FM_HOOK_BL((unsigned int)&s53cx_payload_begin_mapper + 0x18, FM_FocusExr2_pressStarting);
FM_HOOK_BL((unsigned int)&s54_handle_s1_missing_focus_target + 0x60, FM_FocusExr2_missed);
FM_HOOK_BL((unsigned int)&s54_handle_s1_missing_focus_target + 0xb4, FM_FocusExr2_missReported);
FM_HOOK_BL((unsigned int)&s54_handle_s1_missing_focus_target + 0xec, FM_FocusExr2_missReported);
FM_HOOK_BL((unsigned int)&record_parameter6_select_states5_0 + 0x68, FM_FocusExr2_pressEnding);
FM_HOOK_BL((unsigned int)&record_reset_timing_selection_and_clear_flags + 0x20, FM_FocusExr2_pressEnding);
FM_HOOK_BL((unsigned int)&record_parameter6_select_states5_0_2 + 0x50, FM_FocusExr2_pressEnding);
FM_HOOK_BL((unsigned int)&record_parameter6_select_states5_0_3 + 0x50, FM_FocusExr2_pressEnding);
FM_HOOK_BL((unsigned int)&record_status_clear_timing_flags_status1 + 0x8, FM_FocusExr2_pressEnding);
