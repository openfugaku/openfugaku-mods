/* RAM-only fixture: three native page levels and a standalone-page alias. */
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_settings.h"
#include "xpp_menu_entries.h"
extern struct x70_menu_node ui_setup_menu_node;
volatile int nested_test_value;
volatile unsigned int nested_test_seen_context, nested_test_seen_opener, nested_test_probes;
volatile unsigned int nested_test_up_phases[3];
volatile int nested_test_filter_status = 1;
static int filter_registered;
static int record_up(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code == 2)
        ++nested_test_up_phases[phase == X70_MENU_KEY_PRESS ? 0 : phase == X70_MENU_KEY_REPEAT ? 1 : 2];
    return 0;
}
static int probe_context(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    if (!filter_registered) {
        nested_test_filter_status = FM_Input_keyFilterRegister(record_up);
        filter_registered = 1;
    }
    ++nested_test_probes;
    nested_test_seen_context = x70_menu_page_context();
    nested_test_seen_opener = (unsigned int)x70_menu_page_opener();
    return 0;
}
static const struct x70_setting_choice choices[] = {{"off", 0}, {"on", 1}, {0, 0}};
static const char *const labels[] = {"OFF", "ON"};
static const char *root_title(const struct x70_menu_item *item)
{
    (void)item;
    return x70_menu_page_context() == 17 ? "NESTED ROOT" : "BAD ROOT CONTEXT";
}
static const char *child_title(const struct x70_menu_item *item)
{
    (void)item;
    return x70_menu_page_context() == 18 ? "NESTED CHILD" : "BAD CHILD CONTEXT";
}
static const char *shared_title(const struct x70_menu_item *item)
{
    (void)item;
    return x70_menu_page_context() == 23 ? "NESTED SHARED" : "BAD SHARED CONTEXT";
}
static int grandchild_visible(const struct x70_menu_item *item)
{
    (void)item;
    return x70_menu_page_context() == 19;
}
XPP_MENU_TEXT(nested_test_caption_off, "OFF");
XPP_MENU_TEXT(nested_test_caption_on, "ON");
static unsigned int page_value(const struct x70_menu_item *item)
{
    (void)item;
    return nested_test_value ? XPP_MENU_TEXT_WORD(nested_test_caption_on)
                             : XPP_MENU_TEXT_WORD(nested_test_caption_off);
}
static const struct x70_menu_page root = {.title_text = root_title};
static const struct x70_menu_page child = {.title_text = child_title};
static const struct x70_menu_page grandchild = {.title = "NESTED GRANDCHILD"};
static const struct x70_menu_page shared = {.title_text = shared_title};
X70_MENU_ITEM(nested_root, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x9000, .label = "NESTED TEST", .page = &root, .context = 17, .value_resource_fn = page_value,
};
X70_MENU_ITEM(nested_root_action, COMMAND) = {
    .parent_item = &nested_root, .key = 1, .label = "ROOT", .activate = probe_context,
};
X70_MENU_ITEM(nested_child, PAGE) = {
    .parent_item = &nested_root, .key = 0x9001, .label = "CHILD", .page = &child, .context = 18,
};
X70_MENU_ITEM(nested_child_action, COMMAND) = {
    .parent_item = &nested_child, .key = 1, .label = "CHILD", .activate = probe_context,
};
X70_MENU_ITEM(nested_grandchild, PAGE) = {
    .parent_item = &nested_child, .key = 0x9002, .label = "GRANDCHILD", .page = &grandchild, .context = 19,
};
X70_MENU_ITEM(nested_value, VALUE) = {
    .parent_item = &nested_grandchild, .key = 1, .label = "VALUE", .value = &nested_test_value,
    .choices = choices, .choice_labels = labels, .visible = grandchild_visible,
};
X70_MENU_ITEM(nested_shared, PAGE) = {
    .key = 0x9003, .label = "SHARED", .page = &shared,
};
X70_MENU_ITEM(nested_alias, PAGE) = {
    .parent_item = &nested_root, .key = 0x9004, .label = "SHARED", .open_page = &nested_shared, .context = 23, .value_resource_fn = page_value,
};
X70_MENU_ITEM(nested_shared_action, COMMAND) = {
    .parent_item = &nested_shared, .key = 1, .label = "CONTEXT", .activate = probe_context,
};
