#include <stdint.h>
struct fm_menu_node;
extern struct fm_menu_node *volatile menu_cursor;
int menu_setting_get_raw_impl(int setting, int index);
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind);
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child);
int menu_event_post(uint32_t ev, uint32_t setting, uint32_t option, uint32_t a3,
                    uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7);
int menu_msg_send(uint32_t ev, uint32_t setting, uint32_t option, uint32_t a3, uint32_t a4);
int menu_cursor_change_level(int mode, int direction, int index, int kind, int reason);
int menu_rebuild_selected_key(int mode, int action, int index, int setting);
void ui_menu_update_input_state(int key, int arg, int code, int id);
