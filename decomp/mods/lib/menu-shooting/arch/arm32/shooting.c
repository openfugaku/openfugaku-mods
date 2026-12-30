/* lib/menu binding: the shooting menu (ui_shooting_menu_node, 0xa9cc2c,
 * X70: 33 stock rows across five seven-row pages; snap-focus README). */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_menu_shooting.h"
#include "menu_shooting_target.h"

extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_menu_child ui_shooting_menu_children[];
extern const struct x70_menu_record ui_shooting_menu_records[];

FM_NOTICE_EVENT_DEFINE(FM_MenuShootingBound);

/* SHOOTING_ROWS: the selected body's stock rows (X70 33, X30 32). */
/* Mod rows the shooting menu accepts, including SOFTWARE ND,
 * MONOCHROMATIC COLOR, AE BKT SETTING and MULTIPLE EXPOSURE CONTROL (15).
 * Relocated native rows (menu-order's MORE SHOOTING OPTIONS) consume
 * declarations without adding visible rows; a selection that relocates them
 * budgets those declarations here (FM_MENU_SHOOTING_EXTRA_ROWS). */
#define SHOOTING_EXTRA FM_MENU_SHOOTING_EXTRA_ROWS
/* Keep the complete binding within lib/menu's display-order scratch table. */
_Static_assert(SHOOTING_ROWS + SHOOTING_EXTRA <= X70_MENU_ORDER_ROWS, "shooting rows exceed menu ordering capacity");
X70_SHARED struct x70_menu_child x70_menu_shooting_children[SHOOTING_ROWS + SHOOTING_EXTRA + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED struct x70_menu_record x70_menu_shooting_records[SHOOTING_ROWS + SHOOTING_EXTRA];
X70_SHARED const struct x70_menu_item *x70_menu_shooting_items[SHOOTING_EXTRA];
X70_SHARED struct x70_menu_binding x70_menu_shooting = {
    .node = &ui_shooting_menu_node, .stock_children = ui_shooting_menu_children, .stock_records = ui_shooting_menu_records,
    .stock_rows = SHOOTING_ROWS, .children = x70_menu_shooting_children, .records = x70_menu_shooting_records,
    .ui_modes = 1u << 3, .capacity = SHOOTING_EXTRA, .items = x70_menu_shooting_items,
};
X70_MENU_BINDING_CHECKED(x70_menu_shooting);


/* An optional display order, supplied by a layout mod (menu-order). */
extern const int x70_menu_shooting_order[] __attribute__((weak));
extern const unsigned int x70_menu_shooting_order_count __attribute__((weak));
/* The node words below point the stock node at these lists from power-on.
 * Early, they hold the stock rows and the end row, so the menu is complete
 * before the mod rows are bound. */
static void x70_menu_shooting_stock_rows(void)
{
    unsigned int i;
    for (i = 0; i < SHOOTING_ROWS; ++i) {
        x70_menu_shooting_children[i] = ui_shooting_menu_children[i];
        x70_menu_shooting_records[i] = ui_shooting_menu_records[i];
    }
    x70_menu_shooting_children[SHOOTING_ROWS].key = X70_MENU_CHILD_END_KEY;
    x70_menu_shooting_children[SHOOTING_ROWS].node = 0;
}
FM_ON(FM_BootSettings, x70_menu_shooting_stock_rows);

/* Late: binding resolves row text through overlay-47 resource functions,
 * which are in RAM only once the application has loaded its overlays. */
static void x70_menu_shooting_init(void)
{
    if (x70_menu_shooting_order && &x70_menu_shooting_order_count) {
        x70_menu_shooting.order = x70_menu_shooting_order;
        x70_menu_shooting.order_count = x70_menu_shooting_order_count;
    }
    x70_menu_bind(&x70_menu_shooting);
    FM_MenuShootingBound_emit();
}
FM_ON(FM_BootBackground, x70_menu_shooting_init);
X70_MENU_NODE_WORD(ui_shooting_menu_node, 0x18, x70_menu_shooting_children, ui_shooting_menu_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_shooting_menu_node, 0x1c, x70_menu_shooting_records, ui_shooting_menu_records, FM_PHASE_MAIN);
