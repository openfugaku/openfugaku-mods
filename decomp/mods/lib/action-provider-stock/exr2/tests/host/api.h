/* The stock routines the X70 1.10 effects call, for the host check. */
#ifndef HOST_API_H
#define HOST_API_H
void ui_save_electronic_zoom_setting2c6_and_snapshot888(void);
void ui_apply_record_focus_preferences(void);
void ui_apply_setting(unsigned int setting, unsigned int key);
void ui_reset_and_save_electronic_zoom_position(int save);
void ui_input_swap_state(int state);
int ui_record_parameter_has_pending_change(int parameter);
void ui_apply_record_mode_settings(int record_mode, int apply);
int ui_setting_get_current_profile_value_forward(int setting, int index);
void ui_frame_set_field_113c8(int value);
void ui_apply_selected_display_adjustment(unsigned int operation);
void ui_setting_flags_backup(void);
void ui_request_execution_1e_with_value(int request, int value, int option);
int ui_record_avout_dispatch_candidate(void);
void ui_menu_update_input_state(unsigned int event, unsigned int argument, int kind,
                                unsigned int key);
#endif
