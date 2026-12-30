#include "api.h"
#include "x70_menu.h"
#include "x70_text.h"

extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int probe_custom_events;
X70_SHARED int probe_close_result = -2;
X70_SHARED int probe_value;

static int custom_event(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event != X70_MENU_INACTIVE) ++probe_custom_events;
    return -1;
}

static const struct x70_menu_page custom_card = {.title="CUSTOM SCREEN"};

static int custom_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    if (phase == X70_MENU_KEY_PRESS && (key == 4 || key == 9))
        menu_cursor_dispatch_and_refresh(0x11, x70_menu_item_node(item)->index_0, 0x17, 0);
    return 1;
}

static int close_action(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    probe_close_result = x70_menu_close();
    return 0;
}

X70_MENU_ITEM(probe_custom, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x180,
    .label = "CUSTOM SCREEN", .page = &custom_card, .event = custom_event,
    .input = custom_input,
};
X70_MENU_ITEM(probe_custom_home, INFO) = {.parent_item=&probe_custom,.key=0,.label="HOME"};

static const struct x70_menu_page card = { "CLOSE TEST" };
X70_MENU_ITEM(probe_page, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x181,
    .label = "CLOSE CARD", .page = &card,
};
X70_MENU_ITEM(probe_list_close, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x182,
    .label = "CLOSE LIST", .activate = close_action,
};
static const struct x70_setting_choice choices[] = { {"OFF", 0}, {"ON", 1}, {0,0} };
X70_MENU_ITEM(probe_choice, VALUE) = {
    .parent_item = &probe_page, .key = 1,
    .label = "CHOICE", .value = &probe_value, .choices = choices,
};
X70_MENU_ITEM(probe_card_close, COMMAND) = {
    .parent_item = &probe_page, .key = 2,
    .label = "CLOSE", .activate = close_action,
};

/* Callable from the existing RustBoard scanner-context harness; native
 * tests declare that boundary when exercising close from an open popup. */
__attribute__((section(".text.x70mod_runtime")))
int probe_close(void)
{
    probe_close_result = x70_menu_close();
    return probe_close_result;
}
