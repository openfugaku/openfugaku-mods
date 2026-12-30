/* Host stand-in for lib/settings. */
#ifndef TEST_CONTROL_ROWS_SETTINGS_H
#define TEST_CONTROL_ROWS_SETTINGS_H
struct x70_settings_file { int unused; };
struct FM_NativeSettingsTicket;
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket);
#endif
