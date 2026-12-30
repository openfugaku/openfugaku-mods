#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_qfn_native.h"
extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED int fn_action_calls, fn_action_effect, fn_action_disabled, fn_action_value;
X70_SHARED int fn_action_init_status;
X70_SHARED const struct x70_menu_item *fn_action_owner;
static void action(const struct x70_menu_item *item)
{
    ++fn_action_calls;
    fn_action_effect += 7;
    fn_action_owner = item;
}
static int visible(const struct x70_menu_item *item)
{ (void)item; return !fn_action_disabled; }
static const struct x70_setting_choice choices[] = {{"LOW",0},{"HIGH",1},{0,0}};
/* No parent, no node, no popup or choices: only the permanent declaration
 * identity is needed to offer a direct Fn action. */
X70_MENU_ITEM(fn_action_only, COMMAND) = {
    .label="ACTION ONLY", .fn_action=action, .visible=visible
};
X70_MENU_ITEM(fn_action_choices, VALUE) = {
    .q_assignable=1, .qtile_value=x70_menu_qtile_choice_text,
    .parent=&ui_shooting_menu_node, .key=0x130, .label="ACTION AND Q",
    .choices=choices, .value=&fn_action_value, .fn_action=action, .visible=visible
};
X70_MENU_ITEM(fn_action_popup, VALUE) = {
    .q_assignable=1, .qtile_value=x70_menu_qtile_choice_text,
    .parent=&ui_shooting_menu_node, .key=0x131, .label="POPUP",
    .choices=choices, .value=&fn_action_value
};
X70_TEXT_RESOURCE(fn_action_labels[3]) = {
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="ACTION ONLY"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="ACTION AND Q"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="POPUP"}
};
X70_SHARED static struct x70_qfn_menu_binding adapters[3];
X70_SHARED static struct x70_menu_record q_records[2][3];
static void init(void)
{
    fn_action_init_status=X70_QFN_ACTION(FN_ACTION_FIXTURE_COMMAND,adapters[0],fn_action_only,
        fn_action_labels[0],0,0,X70_QFN_ASSIGN_FN);
    if (!fn_action_init_status)
        fn_action_init_status=X70_QFN_ACTION(FN_ACTION_FIXTURE_CHOICES,adapters[1],fn_action_choices,
            fn_action_labels[1],(x70_qfn_record *)q_records[0],3,X70_QFN_ASSIGN_BOTH);
    if (!fn_action_init_status)
        fn_action_init_status=X70_QFN_ACTION(FN_ACTION_FIXTURE_POPUP,adapters[2],fn_action_popup,
            fn_action_labels[2],(x70_qfn_record *)q_records[1],3,X70_QFN_ASSIGN_BOTH);
    if (!fn_action_init_status) fn_action_init_status=x70_qfn_native_bind();
}
FM_ON(FM_BootBackground, init);
void fn_action_set_disabled(unsigned int disabled) { fn_action_disabled=disabled; }
void fn_action_place_after(unsigned int index,unsigned int key_plus_one)
{
    if (index<3) adapters[index].binding.fn_after_key=key_plus_one;
}
/* Test entry points which are otherwise frontend-only, retained explicitly. */
X70_TOOL_ENTRY(x70_qfn_assign);
X70_TOOL_ENTRY(x70_qfn_q_assign);
X70_TOOL_ENTRY(x70_qfn_q_key);
X70_TOOL_ENTRY(x70_qfn_fn_key);
X70_TOOL_ENTRY(x70_qfn_current);
X70_TOOL_ENTRY(x70_qfn_apply);
X70_TOOL_ENTRY(x70_qfn_context);
X70_TOOL_ENTRY(x70_menu_item_node);
X70_TOOL_ENTRY(fn_action_set_disabled);
X70_TOOL_ENTRY(fn_action_place_after);
