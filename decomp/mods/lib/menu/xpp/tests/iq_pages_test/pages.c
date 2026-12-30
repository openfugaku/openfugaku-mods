/* Native I.Q. alias inheritance and stable placeholder-key regression fixture. */
#include "x70_menu.h"
#include "x70_settings.h"
extern struct x70_menu_node ui_shooting_menu_node;
static const struct x70_menu_page root = {.title = "TEST ROOT"};
static const struct x70_menu_page shared = {.title = "TEST SHARED"};
static const struct x70_menu_page child = {.title = "TEST CHILD"};
static const struct x70_menu_page empty = {.title = "EMPTY"};
X70_MENU_ITEM(iq_test_root, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x9000, .label = "TEST ROOT", .page = &root,
};
X70_MENU_ITEM(iq_test_shared, PAGE) = {.key = 0x9001, .label = "TEST SHARED", .page = &shared};
X70_MENU_ITEM(iq_test_child, PAGE) = {
    .parent_item = &iq_test_shared, .key = 0x9002, .label = "TEST CHILD", .page = &child, .context = 24,
};
X70_MENU_ITEM(iq_test_alias, PAGE) = {
    .parent_item = &iq_test_root, .key = 1, .label = "TEST SHARED", .open_page = &iq_test_shared, .context = 23,
};
X70_MENU_ITEM(iq_test_empty, PAGE) = {.key = 0x9003, .label = "EMPTY", .page = &empty};
X70_MENU_ITEM(iq_test_empty_alias, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x9004, .label = "EMPTY", .open_page = &iq_test_empty,
};
X70_MENU_ITEM(iq_test_context_alias, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x9005, .label = "ROOT SHARED",
    .open_page = &iq_test_shared, .context = 23,
};
static int visible(const struct x70_menu_item *item)
{ (void)item; return x70_menu_page_context() == 24; }
static int value;
static const struct x70_setting_choice choices[] = {{"off", 0}, {"on", 1}, {0, 0}};
static const char *const labels[] = {"OFF", "ON"};
X70_MENU_ITEM(iq_test_value, VALUE) = {
    .parent_item = &iq_test_child, .key = 1, .label = "VALUE", .value = &value,
    .choices = choices, .choice_labels = labels, .visible = visible,
};
XPP_MENU_TEXT(iq_test_placeholder, "UNAVAILABLE");
static const struct xpp_menu_layout_row page_rows[] = {
    {.item = &iq_test_alias}, {.placeholder = &iq_test_placeholder},
};
static const struct xpp_menu_layout page_layout = {
    XPP_MENU_LAYOUT_PAGE, page_rows, sizeof page_rows / sizeof page_rows[0], &iq_test_root, 0,
};
static const struct xpp_menu_layout_row image_rows[] = {
    {.stock = XPP_MENU_LAYOUT_STOCK}, {.page = &page_layout},
};
const struct xpp_menu_layout xpp_menu_layouts[] = {
    {XPP_MENU_SETUP_IMAGE, image_rows, sizeof image_rows / sizeof image_rows[0]},
};
const unsigned int xpp_menu_layout_count = sizeof xpp_menu_layouts / sizeof xpp_menu_layouts[0];
