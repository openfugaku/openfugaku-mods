#include "api.h"
#include "x70_menu.h"

extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_menu_item deferred_choice;
extern const struct x70_menu_item deferred_stock_choice;
X70_SHARED int deferred_value;
X70_SHARED unsigned int deferred_changes;

static const struct x70_menu_page page = { "DEFERRED REDRAW" };
static const struct x70_setting_choice choices[] = {
    { "OFF", 0 }, { "ON", 1 }, { 0, 0 }
};

void deferred_changed(int value)
{
    WRITE(deferred_value, value);
    WRITE(deferred_changes, READ(deferred_changes) + 1);
    (void)x70_menu_redraw_after_choice_close(&deferred_choice);
}

void deferred_stock_changed(int value)
{
    WRITE(deferred_value, value);
    (void)x70_menu_redraw_after_choice_close(&deferred_stock_choice);
}

static int other_action(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    return 1;
}

X70_MENU_ITEM(deferred_page, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x120,
    .label = "DEFERRED REDRAW", .page = &page,
};
X70_MENU_ITEM(deferred_choice, VALUE) = {
    .parent_item = &deferred_page, .key = 1,
    .label = "CHOICE", .value = &deferred_value,
    .choices = choices, .changed = deferred_changed,
};
X70_MENU_ITEM(deferred_other, COMMAND) = {
    .parent_item = &deferred_page, .key = 2,
    .label = "OTHER", .activate = other_action,
};
X70_MENU_ITEM(deferred_stock_choice, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = 0x121,
    .label = "STOCK PARENT CHOICE", .value = &deferred_value,
    .choices = choices, .changed = deferred_stock_changed,
};
