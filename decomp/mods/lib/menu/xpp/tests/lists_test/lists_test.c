/* Test mod for lib/menu's X-T20 implementation: one X70_MENU_ITEM on each of the other
 * two stock lists, declared as X70 sources declare them (the parent node named with
 * its X70 type): LIST IQ on the REC menu's I.Q. page (lib/menu-shooting; declared as the
 * one row of LIST IQ PAGE, a page there, which gets its own row) and LIST SETUP
 * on the SET-UP tab's section list (lib/menu-setup); and a page there, LIST PAGE (as
 * lib/dev-tools declares DEVTOOLS), with one row, PAGE ROW. All rows use dynamic
 * choices (OFF, ON) and count their applies. LIST ACTION, last on the SET-UP list, is an
 * action row: MENU/OK or RIGHT calls its .activate, which counts and consumes the key,
 * and registers a key filter (FM_Input_keyFilterRegister) that counts UP's phases and,
 * while lists_test_filter_consume is set, takes LEFT (press, repeats and release).
 * On each UP press the filter also records what the settings-identity exports
 * (xpp_menu_settings.h) report for LIST SETUP, and applies choice
 * lists_test_apply_request - 1 through xpp_menu_item_apply when that is set.
 * Their keys follow catalog_test's, so its entry index stays. */
#include "x70_menu.h"
#include "fm_input.h"
#include "xpp_menu_settings.h"

extern struct x70_menu_node ui_shooting_menu_node;
extern struct x70_menu_node ui_setup_menu_node;

volatile int lists_test_image, lists_test_setup, lists_test_page;
volatile unsigned int lists_test_image_applies, lists_test_setup_applies, lists_test_page_applies;

static const char *const names[] = { "OFF", "ON" };

static unsigned int count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index < 2 ? names[index] : ""; }

static int image_current(const struct x70_menu_item *item) { (void)item; return lists_test_image; }
static void image_apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; lists_test_image = (int)index; ++lists_test_image_applies; }
static int setup_current(const struct x70_menu_item *item) { (void)item; return lists_test_setup; }
static void setup_apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; lists_test_setup = (int)index; ++lists_test_setup_applies; }

static int page_current(const struct x70_menu_item *item) { (void)item; return lists_test_page; }
static void page_apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; lists_test_page = (int)index; ++lists_test_page_applies; }

static const struct x70_menu_choices page_choices = { count, label, page_current, page_apply, 0 };
static const struct x70_menu_choices image_choices = { count, label, image_current, image_apply, 0 };
static const struct x70_menu_choices setup_choices = { count, label, setup_current, setup_apply, 0 };

/* With XPP_MENU_IQ_PAGES (the X-T20) a page on the I.Q. list gets a row that opens it, and
 * LIST IQ is its one row. */
static const struct x70_menu_page lists_test_image_page_declaration = { .title = "LIST IQ PAGE" };
X70_MENU_ITEM(lists_test_image_page, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x8100, .label = "LIST IQ PAGE",
    .page = &lists_test_image_page_declaration,
};
X70_MENU_ITEM(lists_test_image_item, VALUE) = {
    .parent_item = &lists_test_image_page, .key = 1, .label = "LIST IQ",
    .dynamic_choices = &image_choices, .choice_capacity = 2,
};
X70_MENU_ITEM(lists_test_setup_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8101, .label = "LIST SETUP",
    .dynamic_choices = &setup_choices, .choice_capacity = 2,
};

static const struct x70_menu_page lists_test_page_declaration = { .title = "LIST PAGE TITLE" };
X70_MENU_ITEM(lists_test_page_item, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x8102, .label = "LIST PAGE",
    .page = &lists_test_page_declaration,
};
X70_MENU_ITEM(lists_test_page_row, VALUE) = {
    .parent_item = &lists_test_page_item, .key = 0x8103, .label = "PAGE ROW",
    .dynamic_choices = &page_choices, .choice_capacity = 2,
};

volatile unsigned int lists_test_actions;
volatile int lists_test_action_event = -1;

/* UP: presses, repeats, releases seen; LEFT: events taken. */
volatile unsigned int lists_test_filter_up[3], lists_test_filter_taken;
volatile unsigned int lists_test_filter_consume;
volatile int lists_test_filter_status = 1;

/* At the last UP press: LIST SETUP's settings id, whether that id names it again, its
 * current choice, and whether it is staged (open) with which choice. */
volatile unsigned int lists_test_setting_id, lists_test_setting_named, lists_test_setting_current;
volatile int lists_test_setting_staged = -1;
volatile unsigned int lists_test_setting_staged_index = 0xffffffffu;
volatile unsigned int lists_test_apply_request;

static void record_setting(void)
{
    unsigned int index = 0xffffffffu;
    unsigned int id = x70_menu_item_setting(&lists_test_setup_item);
    lists_test_setting_id = id;
    lists_test_setting_named = xpp_menu_item_of_setting(id) == &lists_test_setup_item;
    lists_test_setting_current = xpp_menu_item_current(&lists_test_setup_item);
    lists_test_setting_staged = xpp_menu_item_staged(&lists_test_setup_item, &index);
    lists_test_setting_staged_index = index;
    if (lists_test_apply_request) {
        xpp_menu_item_apply(&lists_test_setup_item, lists_test_apply_request - 1);
        lists_test_apply_request = 0;
    }
}

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code == 2) ++lists_test_filter_up[phase == X70_MENU_KEY_PRESS ? 0 : phase == X70_MENU_KEY_REPEAT ? 1 : 2];
    if (code == 2 && phase == X70_MENU_KEY_PRESS) record_setting();
    if (code != 4 || !lists_test_filter_consume) return 0;
    ++lists_test_filter_taken;
    if (phase == X70_MENU_KEY_RELEASE) lists_test_filter_consume = 0;
    return 1;
}

static int action(const struct x70_menu_item *item, int event)
{
    (void)item;
    lists_test_action_event = event;
    ++lists_test_actions;
    lists_test_filter_status = FM_Input_keyFilterRegister(filter);
    return 0;
}

X70_MENU_ITEM(lists_test_action_item, COMMAND) = {
    .parent = &ui_setup_menu_node, .key = 0x8104, .label = "LIST ACTION", .activate = action,
};
