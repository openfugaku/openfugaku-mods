#include "x70mod.h"
#include "fm_event.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "menu_screen_layout.generated.h"

extern struct x70_menu_node ui_screen_setup_node;
extern const struct x70_menu_child ui_screen_setup_children[];
extern const struct x70_menu_record ui_screen_setup_records[];

enum { STOCK_ROWS = MENU_SCREEN_STOCK_ROWS };
X70_SHARED static struct x70_menu_child children[STOCK_ROWS + X70_MENU_EXTRA + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_record records[STOCK_ROWS + X70_MENU_EXTRA];
X70_SHARED static const struct x70_menu_item *items[X70_MENU_EXTRA];
X70_SHARED struct x70_menu_binding x70_menu_screen = {
    .node = &ui_screen_setup_node,
    .stock_children = ui_screen_setup_children,
    .stock_records = ui_screen_setup_records,
    .stock_rows = STOCK_ROWS, .children = children, .records = records,
    .ui_modes = (1u << 3) | (1u << 5), .capacity = X70_MENU_EXTRA, .items = items, .plain_rows = 1
};
X70_MENU_BINDING_CHECKED(x70_menu_screen);
static void x70_menu_screen_stock_rows(void) { x70_menu_bind_stock_rows(&x70_menu_screen); }
FM_ON(FM_BootSettings, x70_menu_screen_stock_rows);
static void x70_menu_screen_init(void) { x70_menu_bind(&x70_menu_screen); }
FM_ON(FM_BootScreenOn, x70_menu_screen_init);
X70_MENU_NODE_WORD(ui_screen_setup_node, 0x18, children, ui_screen_setup_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_screen_setup_node, 0x1c, records, ui_screen_setup_records, FM_PHASE_MAIN);
