/* lib/menu binding: the SETUP root (ui_setup_menu_node, 0xa93fe0). Its
 * stock rows (15 on the X70, 16 on the X-E2S; generated from reviewed
 * layout evidence) fill wrench 1 and 2 (seven each) and the start of
 * wrench 3, so mod rows land on wrench 3. Reached in SETUP mode and from the REC menu's
 * wrench tabs (both under tab root 0xa9018c). */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "menu_setup_target.h"
#include "x70mod_target.h"

extern struct x70_menu_node ui_setup_menu_node;
extern const struct x70_menu_child ui_setup_menu_children[];
extern const struct x70_menu_record ui_setup_menu_records[];

#define SETUP_ROWS X70MOD_MENU_SETUP_NODE_STOCK_ROWS
typedef char setup_node_layout[sizeof(struct x70_menu_node) == X70MOD_MENU_SETUP_NODE_NODE_BYTES &&
    __builtin_offsetof(struct x70_menu_node, children_18) == X70MOD_MENU_SETUP_NODE_CHILDREN_OFFSET &&
    __builtin_offsetof(struct x70_menu_node, records_1c) == X70MOD_MENU_SETUP_NODE_RECORDS_OFFSET &&
    sizeof(struct x70_menu_child) == X70MOD_MENU_SETUP_NODE_CHILD_BYTES &&
    sizeof(struct x70_menu_record) == X70MOD_MENU_SETUP_NODE_RECORD_BYTES ? 1 : -1];

X70_SHARED struct x70_menu_child x70_menu_setup_children[SETUP_ROWS + FUJIMOD_MENU_SETUP_CAPACITY + 1];
X70_SHARED struct x70_menu_record x70_menu_setup_records[SETUP_ROWS + FUJIMOD_MENU_SETUP_CAPACITY];
X70_SHARED const struct x70_menu_item *x70_menu_setup_items[FUJIMOD_MENU_SETUP_CAPACITY];
X70_SHARED struct x70_menu_binding x70_menu_setup = {
    .node = &ui_setup_menu_node, .stock_children = ui_setup_menu_children, .stock_records = ui_setup_menu_records,
    .stock_rows = SETUP_ROWS, .children = x70_menu_setup_children, .records = x70_menu_setup_records,
    .ui_modes = (1u << 3) | (1u << 5), .capacity = FUJIMOD_MENU_SETUP_CAPACITY, .items = x70_menu_setup_items,
};
X70_MENU_BINDING_CHECKED(x70_menu_setup);

static void x70_menu_setup_stock_rows(void) { x70_menu_bind_stock_rows(&x70_menu_setup); }
FM_ON(FM_BootSettings, x70_menu_setup_stock_rows);
static void x70_menu_setup_init(void)
{
    x70_menu_bind(&x70_menu_setup);
}
FM_ON(FM_BootScreenOn, x70_menu_setup_init);
X70_MENU_NODE_WORD(ui_setup_menu_node, 0x18,
                   x70_menu_setup_children, ui_setup_menu_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_setup_menu_node, 0x1c,
                   x70_menu_setup_records, ui_setup_menu_records, FM_PHASE_MAIN);
