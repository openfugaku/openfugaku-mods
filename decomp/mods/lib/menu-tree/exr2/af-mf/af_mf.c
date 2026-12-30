/* lib/menu binding: SHOOTING MENU > AF/MF SETTING (ui_af_mf_setting_node),
 * the same shape as POWER MANAGEMENT (lib/menu-power): a stock-drawn list
 * whose stock rows keep their places; mod rows follow them. The stock row
 * count is the selected body's located table (X70 eight rows, X100T nine).
 * Two mod rows (af: AF RANGE, AF MISS) for now. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "menu_af_mf_target.h"

extern struct x70_menu_node ui_af_mf_setting_node;
extern const struct x70_menu_child ui_af_mf_setting_children[];
extern const struct x70_menu_record ui_af_mf_setting_records[];

#define STOCK_ROWS FUJIMOD_AF_MF_MENU_STOCK_ROWS
enum { CAPACITY = 2 };
X70_SHARED static struct x70_menu_child children[STOCK_ROWS + CAPACITY + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_record records[STOCK_ROWS + CAPACITY];
X70_SHARED static const struct x70_menu_item *items[CAPACITY];
X70_SHARED static struct x70_menu_binding af_mf_binding = {
    .node = &ui_af_mf_setting_node,
    .stock_children = ui_af_mf_setting_children,
    .stock_records = ui_af_mf_setting_records,
    .stock_rows = STOCK_ROWS, .children = children, .records = records,
    .ui_modes = 1u << 3, .capacity = CAPACITY, .items = items, .plain_rows = 1,
    .no_saved_mod_row = 1
};
X70_MENU_BINDING_CHECKED(af_mf_binding);
static void af_mf_stock_rows(void) { x70_menu_bind_stock_rows(&af_mf_binding); }
FM_ON(FM_BootSettings, af_mf_stock_rows);
static void af_mf_bind(void) { x70_menu_bind(&af_mf_binding); }
FM_ON(FM_BootScreenOn, af_mf_bind);
X70_MENU_NODE_WORD(ui_af_mf_setting_node, 0x18,
                   children, ui_af_mf_setting_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_af_mf_setting_node, 0x1c,
                   records, ui_af_mf_setting_records, FM_PHASE_MAIN);
