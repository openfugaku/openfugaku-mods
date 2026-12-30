/* Test mod for resources/qfn-native on the X-T20 (xpp/README.md). QFN VALUE, an
 * X70_MENU_ITEM with dynamic choices (OFF, ON) on the SET-UP section list, and
 * QFN ACTION, a parentless direct Fn action, are enrolled at late start through actions.def, as shared mods do
 * (X70_QFN_ACTION, then x70_qfn_native_bind). Late start also tries the enrollments the
 * object refuses: the same adapter again, a default Q tile, an item that is not a card
 * declaration, and Q assignment of an item that is not Q-assignable. */
#include "x70_qfn_native.h"
#include "xpp_settings.h"

extern struct x70_menu_node ui_setup_menu_node;
/* The object's counters (qfn_native.c). */
extern unsigned int x70_qfn_native_status, x70_qfn_native_rows, x70_qfn_native_actions;

volatile int qfn_test_value;
volatile unsigned int qfn_test_presses;

static const char *const names[] = { "OFF", "ON" };
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 2; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index < 2 ? names[index] : ""; }
static int current(const struct x70_menu_item *item) { (void)item; return qfn_test_value; }
static void apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; qfn_test_value = (int)index; }
static const struct x70_menu_choices choices = { count, label, current, apply, 0 };
static void press(const struct x70_menu_item *item) { (void)item; ++qfn_test_presses; }

X70_MENU_ITEM(qfn_test_value_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8120, .label = "QFN VALUE",
    .dynamic_choices = &choices, .choice_capacity = 2, .q_assignable = 1,
};
X70_MENU_ITEM(qfn_test_action_item, COMMAND) = {
    .key = 0x8121, .label = "QFN ACTION", .fn_action = press,
};
/* Not a card declaration: the same fields, outside the menu items section. */
static const struct x70_menu_item undeclared = {
    .parent = &ui_setup_menu_node, .key = 0x8122, .label = "UNDECLARED",
    .dynamic_choices = &choices, .choice_capacity = 2, .q_assignable = 1,
};
/* Q assignment asked for an item without .q_assignable: the X70 refuses it. */
X70_MENU_ITEM(qfn_test_fn_only_item, VALUE) = {
    .parent = &ui_setup_menu_node, .key = 0x8123, .label = "QFN FN ONLY",
    .dynamic_choices = &choices, .choice_capacity = 2,
};

X70_TEXT_RESOURCE(qfn_value_label) = { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "QFN VALUE" };
X70_TEXT_RESOURCE(qfn_action_label) = { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "QFN ACTION" };

static struct x70_qfn_menu_binding value_binding, action_binding;
static struct x70_qfn_menu_binding tile_binding, undeclared_binding, fn_only_binding;
static struct x70_menu_record value_records[3], other_records[3];

volatile int qfn_test_status = 1, qfn_test_bind = 1;
volatile int qfn_test_again = 1, qfn_test_tile = 1, qfn_test_undeclared = 1, qfn_test_fn_only = 1;
volatile unsigned int qfn_test_native_status, qfn_test_rows, qfn_test_actions;
volatile unsigned int qfn_test_value_owner, qfn_test_action_owner, qfn_test_assignments;

#define REGISTER(adapter, item, tile, records, capacity, assignments) \
    x70_qfn_menu_register(&(adapter), &(item), X70_ACTION_SURROUND_VIEW, (tile), \
        X70_RESOURCE_ID(qfn_value_label), (x70_qfn_record *)(records), (capacity), (assignments))

static void start(void)
{
#define ACTION(...) if (!qfn_test_status) qfn_test_status = X70_QFN_ACTION(__VA_ARGS__);
    qfn_test_status = 0;
#include "actions.def"
#undef ACTION
    if (!qfn_test_status) qfn_test_bind = x70_qfn_native_bind();
    qfn_test_again = REGISTER(value_binding, qfn_test_value_item, X70_QFN_NO_TILE, value_records, 3,
                              X70_QFN_ASSIGN_BOTH);
    qfn_test_tile = REGISTER(tile_binding, qfn_test_fn_only_item, 0, other_records, 3, X70_QFN_ASSIGN_FN);
    qfn_test_undeclared = REGISTER(undeclared_binding, undeclared, X70_QFN_NO_TILE, other_records, 3,
                                   X70_QFN_ASSIGN_FN);
    qfn_test_fn_only = REGISTER(fn_only_binding, qfn_test_fn_only_item, X70_QFN_NO_TILE, other_records, 3,
                                X70_QFN_ASSIGN_BOTH);
    qfn_test_native_status = x70_qfn_native_status;
    qfn_test_rows = x70_qfn_native_rows;
    qfn_test_actions = x70_qfn_native_actions;
    qfn_test_value_owner = (unsigned int)value_binding.binding.owner;
    qfn_test_action_owner = (unsigned int)action_binding.binding.owner;
    qfn_test_assignments = value_binding.binding.assignments | action_binding.binding.assignments << 4;
}
XPP_LATE_START(start);
