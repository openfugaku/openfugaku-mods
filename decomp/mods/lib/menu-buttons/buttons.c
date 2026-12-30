/* Append to BUTTON/DIAL, or reuse SET-UP's existing binding on X30. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_menu.h"
#include "menu_buttons_target.h"

/* X30 has no BUTTON/DIAL root. Its generated parent is SET-UP, whose single
 * binding owns all appended rows; native Fn's button list stays untouched. */
#if X70_MENU_NODE_BYTES == 0x24
extern struct x70_menu_node ui_button_dial_menu_node;
extern const struct x70_menu_child ui_button_dial_menu_children[];
extern const struct x70_menu_record ui_button_dial_menu_records[];
#endif
#if !FUJIMOD_BUTTON_MENU_REUSES_SETUP
/* The located list's node and stock tables, as generated addresses. */
#define BUTTON_DIAL_NODE ((struct x70_menu_node *)FUJIMOD_BUTTON_MENU_NODE)
#define BUTTON_DIAL_CHILDREN ((const struct x70_menu_child *)FUJIMOD_BUTTON_MENU_CHILDREN)
#define BUTTON_DIAL_RECORDS ((const struct x70_menu_record *)FUJIMOD_BUTTON_MENU_RECORDS)

#define BUTTON_DIAL_ROWS FUJIMOD_BUTTON_MENU_STOCK_ROWS
#define BUTTON_DIAL_EXTRA FUJIMOD_BUTTON_MENU_CAPACITY
X70_SHARED struct x70_menu_child x70_menu_buttons_children[BUTTON_DIAL_ROWS + BUTTON_DIAL_EXTRA + 1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED struct x70_menu_record x70_menu_buttons_records[BUTTON_DIAL_ROWS + BUTTON_DIAL_EXTRA];
X70_SHARED const struct x70_menu_item *x70_menu_buttons_items[BUTTON_DIAL_EXTRA];
X70_SHARED struct x70_menu_binding x70_menu_buttons = {
#if X70_MENU_NODE_BYTES == 0x24
    .node = &ui_button_dial_menu_node, .stock_children = ui_button_dial_menu_children,
    .stock_records = ui_button_dial_menu_records,
#else
    .node = BUTTON_DIAL_NODE, .stock_children = BUTTON_DIAL_CHILDREN,
    .stock_records = BUTTON_DIAL_RECORDS,
#endif
    .stock_rows = BUTTON_DIAL_ROWS,
    .children = x70_menu_buttons_children, .records = x70_menu_buttons_records,
    .ui_modes = FUJIMOD_BUTTON_MENU_UI_MODES, .capacity = BUTTON_DIAL_EXTRA, .items = x70_menu_buttons_items,
    .plain_rows = 1,
};
X70_MENU_BINDING_CHECKED(x70_menu_buttons);

static void x70_menu_buttons_stock_rows(void) { x70_menu_bind_stock_rows(&x70_menu_buttons); }
FM_ON(FM_BootSettings, x70_menu_buttons_stock_rows);
static void x70_menu_buttons_init(void)
{
    x70_menu_bind(&x70_menu_buttons);
}
FM_ON(FM_BootScreenOn, x70_menu_buttons_init);
#if X70_MENU_NODE_BYTES == 0x24
FM_HOOK_WORD((unsigned int)&ui_button_dial_menu_node + FUJIMOD_BUTTON_MENU_CHILDREN_OFFSET,
              x70_menu_buttons_children, ui_button_dial_menu_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)&ui_button_dial_menu_node + FUJIMOD_BUTTON_MENU_RECORDS_OFFSET,
              x70_menu_buttons_records, ui_button_dial_menu_records, FM_PHASE_MAIN);
#else
FM_HOOK_WORD((unsigned int)BUTTON_DIAL_NODE + FUJIMOD_BUTTON_MENU_CHILDREN_OFFSET,
              x70_menu_buttons_children, BUTTON_DIAL_CHILDREN, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)BUTTON_DIAL_NODE + FUJIMOD_BUTTON_MENU_RECORDS_OFFSET,
              x70_menu_buttons_records, BUTTON_DIAL_RECORDS, FM_PHASE_STARTUP);
#endif
#endif
