/* The camera's own functions and state that the pixel shift parts use. The names are addresses of the target
 * (firmware/<body>/mod-stock-addresses.json); what each one does is said behind its macro. */
#ifndef PIXEL_SHIFT_STOCK_H
#define PIXEL_SHIFT_STOCK_H
#include "fm_hook.h"

typedef unsigned long long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef int i32;
typedef short i16;

#define R8(a)  (*(volatile u8 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R32(a) (*(volatile u32 *)(a))
#define CODE   __attribute__((used, noinline))

extern char
    battery_level[], card_1_present[], card_1_state[], card_2_present[], card_2_state[], card_photos_left[],
    cfgstore_get16[], cfgstore_get8_wrapper[], clarity_live_view_copy[], clarity_photo_copy[], clarity_setting_byte[],
    clarity_ui_copy[], display_event_pending[], exposure_bar_draw[], exposure_row_draw[], exposure_scale_draw[],
    focus_lock_state[], input_ccd_raw[], input_cont_mode[], input_focus_mode[], input_image_review[],
    input_is_mode[], input_record_mode[], input_self_timer[], input_shutter_step[], input_shutter_type[],
    input_tether_camera_keys[], input_tether_card_too[], input_tether_recording[], interval_timer_screen_draw[],
    interval_timer_screen_draw_pointer[], key_scan_drive_dial_adv[], key_scan_drive_dial_hdr[],
    key_scan_drive_dial_states[], key_scan_remote_s1_state[], key_scan_remote_s2_state[], key_scan_s1_state[],
    key_scan_s2_state[], lens_distance_tables[], lens_error_focus[], lens_error_iris[], lens_error_zoom[],
    lens_focus_mode[], lens_focus_move[], lens_focus_moving[], lens_focus_moving_2[], lens_focus_position[],
    lens_focus_room[], lens_focus_sensitivity[], lens_focus_stop[], lens_move_slot_busy[], lens_ring_slot_busy[],
    lens_table_distances[], lens_task_state[], lens_zoom_index[], mode_change_running[], mode_change_running_2[],
    photos_in_flight[], rec_input_block[], rec_input_pointer[], release_masked[], screen_battery_low[],
    screen_battery_state[], screen_battery_warning[], screen_drive_icon_hidden[], screen_focus_is_manual[],
    screen_focus_is_manual_2[], screen_has_exposure_scale[], screen_hot_state[], screen_item_shown[],
    screen_part_battery_empty[], screen_part_battery_low[], screen_part_hot[], screen_part_warm[],
    screen_part_warm_2[], screen_two_pictures[], screen_warm_state[], sensor_raw_done[], sensor_receiver_state[],
    sensor_reduced_dma[], sensor_reduced_done[], sensor_still_state[], shown_values_block[], software_timer_ready[],
    software_timer_start[], stabilizer_axis_send[], stabilizer_mode_send[], stabilizer_value_send[], still_exposed[],
    still_next_ready[], still_request_id[], still_review_over[], still_running[], tether_action[],
    tether_photos_left[], tether_reply_due[], tether_ui_state[], ui_mode[], ui_mode_pending[], ui_post_message[],
    ui_requests_out[], ui_state[], uilib_part_colours[], uilib_part_draw[], uilib_screen_end[], uilib_screen_end_2[],
    uilib_text_width[];

/* the state that more than one part looks at */
#define UI_MODE       R8(ui_mode)           /* 3 REC, 4 playback, 13 sleep, 14 power-off, 15 forced power-off */
#define UI_PENDING    R8(ui_mode_pending)   /* the mode that comes next, same numbers, 0 = none */
/* 6 = plain live view, 7 = the magnified view of the focus ring, 0x0d half press, 0x12 full press, 0x29 = menu, 0x37 = a computer gives the orders. A page of FujiMod's own lies over the
 * live view without the UI task knowing: for us it is a menu too */
extern volatile u32 ps_page_up;            /* options.c */
#define UI_STATE      ((u16)(ps_page_up ? 0x29u : R16(ui_state)))
#define RECORD_MODE   R8(input_record_mode) /* 0x21..0x24 = P A S M, 0x2d = movie */
#define RELEASE_MASKED R8(release_masked)   /* 1 = S1 and S2 take no photo until S1 is released; stock sets it when a press closes some of its screens. WRITTEN by set.c and focus_move.c */
#define POSITION      (*(volatile i16 *)lens_focus_position)            /* of the lens, in its own units; larger = nearer */
#define ZOOM          ((i32 (*)(void))lens_zoom_index)                  /* number of the lens' table, 0 for a prime lens */
#define SETTING       ((u32 (*)(u32))cfgstore_get8_wrapper)             /* one byte of the camera's or (0x420000..) the lens' settings */
#define SETTING_16    ((u32 (*)(u32))cfgstore_get16)
#endif
