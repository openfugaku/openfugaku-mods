/* Declarative card fixture. No manual tree-slot writes or RAM patches. */
#include "api.h"
#include "x70_menu.h"

extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int probe_actions;
#ifdef PROBE_CHOICES8
X70_SHARED int probe_value = 7;
#else
X70_SHARED int probe_value = 1;
#endif
static int action(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event == 0x10 || event == 10 || event == 11) { ++probe_actions; return 1; }
    return -1;
}
static const char *action_value(const struct x70_menu_item *item)
{
    (void)item;
    return READ(probe_actions) ? "DONE" : "READY";
}
static const struct x70_menu_page card = { "PAGE PROBE" };
static const struct x70_menu_page nested = { "NESTED PAGE" };
const char *const probe_choice_labels[] = { "OFF", "ON", "LEVEL 3", "LEVEL 4", "LEVEL 5", "LEVEL 6", "LEVEL 7", "LEVEL 8" };
static const struct x70_setting_choice choices[] = {
    {"OFF", 0}, {"ON", 1},
#ifdef PROBE_CHOICES8
    {"LEVEL 3", 2}, {"LEVEL 4", 3}, {"LEVEL 5", 4}, {"LEVEL 6", 5}, {"LEVEL 7", 6}, {"LEVEL 8", 7},
#endif
    {0, 0}
};
X70_MENU_ITEM(probe_page, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x100,
    .label = "PAGE PROBE", .page = &card,
    .icon_resource = X70_MENU_BITMAP(0x4e7),
};
X70_MENU_ITEM(probe_action, COMMAND) = {
    .parent_item = &probe_page, .key = 1,
    .label = "ACTION", .activate = action, .value_text = action_value,
    .icon_resource = X70_MENU_BITMAP(0x4e7),
};
X70_MENU_ITEM(probe_choice, VALUE) = {
    .parent_item = &probe_page, .key = 2,
    .label = "OPTION", .value = &probe_value, .choices = choices, .choice_labels = probe_choice_labels,
    .icon_resource = X70_MENU_BITMAP(0x4e7),
};
X70_MENU_ITEM(probe_nested, PAGE) = {
    .parent_item = &probe_page, .key = 3,
    .label = "NESTED", .page = &nested, .value_label = "OPEN",
    .icon_resource = X70_MENU_BITMAP(0x4e7),
};
X70_MENU_ITEM(probe_nested_action, COMMAND) = {
    .parent_item = &probe_nested, .key = 1,
    .label = "INNER ACTION", .activate = action,
};
#ifdef PROBE_SCROLL
#define EXTRA(name, key_value, setting_value, text) \
    X70_MENU_ITEM(name, COMMAND) = { .parent_item = &probe_page, .key = key_value, \
        .label = text, .activate = action, .value_label = "READY" }
EXTRA(probe_four, 4, 0x795, "FOUR");
EXTRA(probe_five, 5, 0x796, "FIVE");
EXTRA(probe_six, 6, 0x797, "SIX");
EXTRA(probe_seven, 7, 0x798, "SEVEN");
EXTRA(probe_eight, 8, 0x799, "EIGHT");
#endif
