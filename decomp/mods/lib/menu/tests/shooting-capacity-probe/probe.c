/* The shipped selection appends thirteen rows to the SHOOTING MENU. A binding
 * smaller than that silently refuses the highest-key rows during boot. */
#include "api.h"
#include "x70_menu.h"

extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int capacity_actions;

static int action(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event == 0x10 || event == 10 || event == 11) { ++capacity_actions; return 1; }
    return -1;
}

#define ROW(n, key_value, text) \
    X70_MENU_ITEM(capacity_##n, COMMAND) = { \
        .parent = &ui_shooting_menu_node, .key = key_value, \
        .label = text, .activate = action, .value_label = "READY" }

ROW(0, 0x200, "CAPACITY 0");
ROW(1, 0x201, "CAPACITY 1");
ROW(2, 0x202, "CAPACITY 2");
ROW(3, 0x203, "CAPACITY 3");
ROW(4, 0x204, "CAPACITY 4");
ROW(5, 0x205, "CAPACITY 5");
ROW(6, 0x206, "CAPACITY 6");
ROW(7, 0x207, "CAPACITY 7");
ROW(8, 0x208, "CAPACITY 8");
ROW(9, 0x209, "CAPACITY 9");
ROW(10, 0x20a, "CAPACITY 10");
ROW(11, 0x20b, "CAPACITY 11");
ROW(12, 0x20c, "CAPACITY 12");
