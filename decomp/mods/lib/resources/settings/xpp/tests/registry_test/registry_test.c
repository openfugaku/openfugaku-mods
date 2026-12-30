/* Test mod for resources/settings on the X-T20 (xpp/README.md): REGISTRY ITEM, an
 * X70_MENU_ITEM on the SET-UP section list with dynamic choices (OFF, ON), and one
 * registration made at late start, with an automatic id. Late start also tries two
 * registrations the registry must refuse (the same owner again; a declared id in the
 * item range) and registers a key filter. On each UP press the filter records what
 * the registry reports for both settings and for an id nothing owns. */
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_mod_settings.h"
#include "x70_stock_choices.h"
#include "xpp_settings.h"

extern struct x70_menu_node ui_setup_menu_node;

volatile int registry_test_value;

static const char *const names[] = { "OFF", "ON" };
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index < 2 ? names[index] : ""; }
static int current(const struct x70_menu_item *item) { (void)item; return registry_test_value; }
static void apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; registry_test_value = (int)index; }
static const struct x70_menu_choices choices = { count, label, current, apply, 0 };

X70_MENU_ITEM(registry_test_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8110, .label = "REGISTRY ITEM",
    .dynamic_choices = &choices, .choice_capacity = 2,
};

/* The registration: committed key 3 of 4. */
static unsigned int setting_current(void *context) { (void)context; return 3; }
static unsigned int setting_count(void *context) { (void)context; return 4; }
static unsigned int setting_key(void *context, unsigned int index) { (void)context; return index; }
static const struct x70_mod_setting setting = {
    .current = setting_current, .count = setting_count, .key = setting_key, .resource = setting_key,
};
static const struct x70_mod_setting in_item_range = {
    .id = X70_MOD_SETTING_FIRST + 1,
    .current = setting_current, .count = setting_count, .key = setting_key, .resource = setting_key,
};
static struct x70_mod_setting_state state, again_state, range_state;

volatile int registry_test_register = 1, registry_test_again = 1, registry_test_range = 1;
volatile int registry_test_filter = 1;
volatile unsigned int registry_test_status, registry_test_count, registry_test_presses;
/* What the registry reports at the last UP press. */
volatile unsigned int registry_test_setting_id, registry_test_setting_current;
volatile int registry_test_setting_registered = -1;
volatile unsigned int registry_test_item_id, registry_test_item_setting, registry_test_item_current;
volatile int registry_test_item_registered = -1, registry_test_item_preview = -1;
volatile unsigned int registry_test_unowned_current;
volatile int registry_test_unowned_registered = -1;

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int key = 0xffffffffu;
    (void)operation;
    if (code != 2 || phase != X70_MENU_KEY_PRESS) return 0;   /* UP presses */
    registry_test_setting_id = x70_mod_setting_id_for_owner(&setting);
    registry_test_setting_current = x70_mod_setting_current(registry_test_setting_id);
    registry_test_setting_registered = x70_mod_setting_is_registered(registry_test_setting_id);
    registry_test_item_id = x70_mod_setting_id_for_owner(&registry_test_item);
    registry_test_item_setting = x70_menu_item_setting(&registry_test_item);
    registry_test_item_current = x70_mod_setting_current(registry_test_item_id);
    registry_test_item_registered = x70_mod_setting_is_registered(registry_test_item_id);
    registry_test_item_preview = x70_mod_setting_preview(registry_test_item_id, &key);
    registry_test_unowned_current = x70_mod_setting_current(X70_MOD_SETTING_LIMIT - 1);
    registry_test_unowned_registered = x70_mod_setting_is_registered(X70_MOD_SETTING_LIMIT - 1);
    x70_stock_choice_changed(registry_test_item_id);
    ++registry_test_presses;
    return 0;
}

static void start(void)
{
    registry_test_register = (x70_mod_setting_register)(&setting, &state, &setting);
    registry_test_again = (x70_mod_setting_register)(&setting, &again_state, &setting);
    registry_test_range = (x70_mod_setting_register)(&in_item_range, &range_state, &in_item_range);
    registry_test_status = x70_mod_settings_status;
    registry_test_count = x70_mod_settings_count;
    registry_test_filter = FM_Input_keyFilterRegister(filter);
}
XPP_LATE_START(start);
