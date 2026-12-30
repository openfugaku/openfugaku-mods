#ifndef RECIPES_PREVIEW_HOST_API_H
#define RECIPES_PREVIEW_HOST_API_H
/* The stock calls ../preview.c makes, defined by preview_check.c. */
void ui_update_setting_value_snapshot(unsigned int page, unsigned int setting);
void ui_backup_snapshot_active_body_forward(void);
void ui_copy_input_snapshot(void *to, const void *from);
void ui_input_swap_state(int state);
void ui_restore_backup_body_and_input_snapshot(void);
#endif
