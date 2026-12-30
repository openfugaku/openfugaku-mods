#ifndef SETTINGS_GATES_H
#define SETTINGS_GATES_H

/* Stock entry points the gates replace (X70 names). */
int ui_setting_availability(unsigned int setting, unsigned int key);
void ui_apply_setting(unsigned int setting, unsigned int key);
void ui_setting_set_current_profile_value(unsigned int setting, unsigned int key, int image);
int overlay_choice_setting_available(unsigned int event, unsigned int setting);
unsigned int ui_setting_lookup_available(int mode, unsigned int setting, unsigned int key);
void ui_menu_update_input_state(unsigned int event, unsigned int argument, int kind, unsigned int setting);
unsigned int ui_translate_setting_value(int phase, unsigned int menu_key, int setting);

/* The gates, each with its stock entry's prototype (hooks.c). */
int fm_settings_availability_gate(unsigned int setting, unsigned int key);
void fm_settings_apply_gate(unsigned int setting, unsigned int key);
void fm_settings_profile_gate(unsigned int setting, unsigned int key, int image);
int fm_settings_override_gate(unsigned int event, unsigned int setting);
unsigned int fm_settings_lookup_gate(int mode, unsigned int setting, unsigned int key);
void fm_settings_input_gate(unsigned int event, unsigned int argument, int kind, unsigned int setting);
unsigned int fm_settings_translate_gate(int phase, unsigned int menu_key, int setting);

/* Set at FM_BootScreenOn; before it, profile writes of mod ids are refused. */
extern int fm_settings_profile_ready;

#endif
