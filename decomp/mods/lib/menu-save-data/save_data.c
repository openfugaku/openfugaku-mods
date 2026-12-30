/* Append to the selected body's located SAVE DATA SET-UP list. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_menu.h"
#include "menu_save_data_target.h"

extern struct x70_menu_node ui_save_data_menu_node;
extern const struct x70_menu_child ui_save_data_menu_children[];
extern const struct x70_menu_record ui_save_data_menu_records[];

#if !FUJIMOD_SAVE_DATA_MENU_REUSES_SETUP
#define SAVE_DATA_ROWS FUJIMOD_SAVE_DATA_MENU_STOCK_ROWS
#define SAVE_DATA_EXTRA FUJIMOD_SAVE_DATA_MENU_CAPACITY
X70_SHARED struct x70_menu_child x70_menu_save_data_children[SAVE_DATA_ROWS + SAVE_DATA_EXTRA + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED struct x70_menu_record x70_menu_save_data_records[SAVE_DATA_ROWS + SAVE_DATA_EXTRA];
X70_SHARED const struct x70_menu_item *x70_menu_save_data_items[SAVE_DATA_EXTRA];
X70_SHARED struct x70_menu_binding x70_menu_save_data = {
    .node = &ui_save_data_menu_node, .stock_children = ui_save_data_menu_children,
    .stock_records = ui_save_data_menu_records,
    .stock_rows = SAVE_DATA_ROWS,
    .children = x70_menu_save_data_children, .records = x70_menu_save_data_records,
    .ui_modes = FUJIMOD_SAVE_DATA_MENU_UI_MODES, .capacity = SAVE_DATA_EXTRA, .items = x70_menu_save_data_items,
    .plain_rows = 1,
};
X70_MENU_BINDING_CHECKED(x70_menu_save_data);

static void x70_menu_save_data_stock_rows(void) { x70_menu_bind_stock_rows(&x70_menu_save_data); }
FM_ON(FM_BootSettings, x70_menu_save_data_stock_rows);
static void x70_menu_save_data_init(void)
{
    x70_menu_bind(&x70_menu_save_data);
}
FM_ON(FM_BootScreenOn, x70_menu_save_data_init);
FM_HOOK_WORD((unsigned int)&ui_save_data_menu_node + FUJIMOD_SAVE_DATA_MENU_CHILDREN_OFFSET,
              x70_menu_save_data_children, ui_save_data_menu_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)&ui_save_data_menu_node + FUJIMOD_SAVE_DATA_MENU_RECORDS_OFFSET,
              x70_menu_save_data_records, ui_save_data_menu_records, FM_PHASE_MAIN);
#endif
