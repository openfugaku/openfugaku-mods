/* lib/menu binding: SET-UP > POWER MANAGEMENT (ui_power_management_node,
 * 0xa93c6c), the same shape as SCREEN SET-UP (lib/menu-screen): a stock-drawn
 * plain list whose two stock rows (AUTO POWER OFF, HIGH PERFORMANCE) keep
 * their places; mod rows follow them. One mod row (QUICK START) for now. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"

extern struct x70_menu_node ui_power_management_node;
extern const struct x70_menu_child ui_power_management_children[];
extern const struct x70_menu_record ui_power_management_records[];

enum { STOCK_ROWS = 2, CAPACITY = 1 };
X70_SHARED static struct x70_menu_child children[STOCK_ROWS + CAPACITY + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_record records[STOCK_ROWS + CAPACITY];
X70_SHARED static const struct x70_menu_item *items[CAPACITY];
X70_SHARED struct x70_menu_binding x70_menu_power = {
    .node = &ui_power_management_node,
    .stock_children = ui_power_management_children,
    .stock_records = ui_power_management_records,
    .stock_rows = STOCK_ROWS, .children = children, .records = records,
    .ui_modes = (1u << 3) | (1u << 5), .capacity = CAPACITY, .items = items, .plain_rows = 1
};
X70_MENU_BINDING_CHECKED(x70_menu_power);
static void x70_menu_power_stock_rows(void) { x70_menu_bind_stock_rows(&x70_menu_power); }
FM_ON(FM_BootSettings, x70_menu_power_stock_rows);
static void x70_menu_power_init(void) { x70_menu_bind(&x70_menu_power); }
FM_ON(FM_BootScreenOn, x70_menu_power_init);
FM_HOOK_WORD((unsigned int)&ui_power_management_node.children_18,
              children, ui_power_management_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)&ui_power_management_node.records_1c,
              records, ui_power_management_records, FM_PHASE_MAIN);
