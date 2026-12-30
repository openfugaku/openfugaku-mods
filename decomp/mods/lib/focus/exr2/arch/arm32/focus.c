#include "x70mod.h"
#include "ui/record/ui_input_settings.h"
#include "../../../include/fm_focus.h"

#define MANUAL_FOCUS 0          /* ui_input_settings.focus_mode: M */
/* The record request a focus move holds until it completes. */
#define MOVE_REQUEST ((2u << 24) | (7u << 16))

extern int record_mode_read_position(void);
extern int lens_control_get_valid_resource_index(void);
/* Stock's infinity position for a zoom row, the one the MF distance bar
 * measures from. */
extern int s54_convert_scaled_input_pair_to_short(int zoom_row, int second);
extern unsigned int ui_category_code_bit_is_set(unsigned int code);
extern void ui_frame_set_field_f758(unsigned short amount);
extern void ui_request_execution5f_with_policy_event_class(int);
extern int ui_record_control_dispatch_candidate(void);
extern void record_apply_saved_work_triplet(void);
extern void record_clear_work_flag_0800(void);
extern void FM_Focus_turned(void) __attribute__((weak));

/* overlay_append_aperture_label prints ov48u_record_state->+0x136 / 100. */
struct aperture_display {
    unsigned char reserved_000[0x136];
    unsigned short f_number;
};
extern struct aperture_display *volatile ov48u_record_state;

bool FM_Focus_isManual(void) { return ui_input_settings.focus_mode == MANUAL_FOCUS; }

bool FM_Focus_position(int16_t *position) { return FM_Focus_reading(record_mode_read_position(), position); }

int16_t FM_Focus_infinity(void)
{
    return (int16_t)s54_convert_scaled_input_pair_to_short(lens_control_get_valid_resource_index(), 0);
}

void FM_Focus_startMove(int16_t change)
{
    ui_frame_set_field_f758((unsigned short)change);
    ui_request_execution5f_with_policy_event_class(2);
    (void)ui_record_control_dispatch_candidate();
}

bool FM_Focus_isMoving(void) { return ui_category_code_bit_is_set(MOVE_REQUEST) != 0; }

/* The stock MF path clears the request amount once it is used. */
void FM_Focus_endMove(void) { ui_frame_set_field_f758(0); }

unsigned int FM_Focus_fNumber(void)
{
    struct aperture_display *display = ov48u_record_state;
    return display ? display->f_number : 0;
}

/* The record task stores each new MF distance (record_apply_saved_work_triplet)
 * and clears work flag 0x800 every time; the
 * UI hears only the bar turning valid (0x82e). */
static void distance_stored(void)
{
    static int16_t last;
    int16_t position = last;
    (void)FM_Focus_position(&position);
    record_clear_work_flag_0800();
    if (position != last && FM_Focus_turned) FM_Focus_turned();
    last = position;
}

FM_HOOK_CALL(record_apply_saved_work_triplet, record_clear_work_flag_0800, 1, distance_stored);
