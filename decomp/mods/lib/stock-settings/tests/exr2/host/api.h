/* The stock calls exr2/settings.c makes, for the host DRIVE check. */
#ifndef API_H
#define API_H

int ui_setting_get_current_profile_value_forward(int setting, int profile);
void ui_setting_set_current_profile_value_forward(int setting, int value, int profile);
int uicom_map_setting_code(unsigned int setting, int value, int from, int to);
int ui_setting_availability(int setting, unsigned int value);
unsigned int ui_setting_current_value(unsigned int setting);
void ui_apply_setting(unsigned int setting, unsigned int value_code);
int ui_select_record_action_with_setting_override(void);
int ui_record_mode_from_command(unsigned int command);
void ui_prepare_record_mode_settings(int mode);

#endif
