#include "x70_mod_settings_qfn.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fujimod_binding_provider.h"
#include "api.h"
#include "../function_input_fixture.h"
#include "x70_qfn.h"
#include "x70_walkthrough_native.h"
#if X70_MENU_NODE_BYTES == 0x24
#include "ui/core/ui_core_frame_state.h"
#endif
#include "ui/record/frame_policy.h"
#include "settings/setting_value_tables.h"
X70_SHARED unsigned int qfn_fixture_value=1, qfn_fixture_effect=1;
X70_SHARED unsigned int qfn_fixture_commits, qfn_fixture_previews, qfn_fixture_restores;
X70_SHARED unsigned int qfn_fixture_disabled, qfn_fixture_init_status;
X70_SHARED unsigned int qfn_fixture_runtime_id, qfn_fixture_prefix;
X70_SHARED x70_qfn_child qfn_fixture_choices[5];
X70_SHARED x70_qfn_record qfn_fixture_values[4],qfn_fixture_q_values[4];
X70_SHARED x70_qfn_child qfn_fixture_q_catalog_children[50], qfn_fixture_fn_children[80];
X70_SHARED x70_qfn_record qfn_fixture_q_catalog_records[49], qfn_fixture_fn_records[79];
X70_SHARED struct s4_setting_code_row qfn_fixture_q_codes[256];
X70_SHARED struct s4_setting_code_row qfn_fixture_fn_codes[64];

X70_SHARED x70_qfn_node qfn_fixture_node={.index_0=0x9f,
    .children_18=qfn_fixture_choices,.records_1c=qfn_fixture_values,.value_20=1};
X70_SHARED x70_qfn_node qfn_fixture_q_choice_node={.index_0=0xad,
    .children_18=qfn_fixture_choices,.records_1c=qfn_fixture_q_values,.value_20=1};
X70_TEXT_RESOURCE(qfn_fixture_label)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="MOD RANGE"};
X70_TEXT_RESOURCE(qfn_fixture_names[4])={
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="LOW"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="NORMAL"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="LOCKED"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="HIDDEN"}};
static unsigned int current(void *p) {(void)p;return qfn_fixture_value;}
static unsigned int count(void *p) {(void)p;return 4;}
static unsigned int key(void *p,unsigned int i) {(void)p;return i;}
static unsigned int resource(void *p,unsigned int i) {(void)p;return (unsigned int)&qfn_fixture_names[i];}
static int status(void *p) {(void)p;return qfn_fixture_disabled?2:0;}
static int value_status(void *p,unsigned int k) {(void)p;return k==2?2:k==3?3:0;}
static void commit(void *p,unsigned int k) {(void)p;qfn_fixture_value=qfn_fixture_effect=k;++qfn_fixture_commits;}
static void preview(void *p,unsigned int k) {(void)p;qfn_fixture_effect=k;++qfn_fixture_previews;}
static void restore(void *p,unsigned int k) {(void)p;qfn_fixture_effect=k;++qfn_fixture_restores;}
const struct x70_mod_setting qfn_fixture_setting={.parent_setting=5,
    .current=current,.count=count,.key=key,.resource=resource,.row_status=status,
    .value_status=value_status,.apply=commit};
static struct x70_mod_setting dispatch_setting;
struct x70_qfn_binding qfn_fixture_binding={.owner=&dispatch_setting,
    .setting=&qfn_fixture_setting,.tile=3,.assignments=X70_QFN_ASSIGN_BOTH,
    .label=(unsigned int)&qfn_fixture_label,.choices=&qfn_fixture_q_choice_node,
    .popup=&qfn_fixture_node,.preview=preview,.restore=restore};
/* These are explicit test adapters, NOT a production replacement for the
 * settings owner's entry gates. Calls use the installed stock entry otherwise. */
unsigned int qfn_fixture_current(unsigned int id)
{
    unsigned int k;
    return x70_qfn_current(id,&k)?k:ui_setting_current_value(id);
}
void qfn_fixture_apply(unsigned int id,unsigned int k)
{
    if (!x70_qfn_apply(id,k)) ui_apply_setting(id,k);
}
void qfn_fixture_open(int stage,int menu,int kind,int setting)
{
    ui_restore_menu_setting_context(stage,menu,kind,setting);
    x70_qfn_context(stage,menu,kind,setting,0);
}
void qfn_fixture_close(int stage,int menu,int kind,int setting,int accept)
{
    ui_restore_menu_setting_context(stage,menu,kind,setting);
    x70_qfn_context(stage,menu,kind,setting,accept);
}
void qfn_fixture_snapshot(int action,int setting)
{
    x70_qfn_snapshot(action,setting);
    ui_update_setting_value_snapshot(action,setting);
}
static unsigned int dispatch_current(void *p)
{
    unsigned int k;
    return x70_qfn_current(qfn_fixture_runtime_id,&k)?k:current(p);
}
static void dispatch_apply(void *p,unsigned int k)
{
    if (!x70_qfn_apply(qfn_fixture_runtime_id,k)) commit(p,k);
}
/* Explicit settings-owner adapter for this fixture, separate from the raw
 * descriptor passed to the receiver. Fn's popup staging still needs its hook. */
static struct x70_mod_setting dispatch_setting={.parent_setting=5,
    .current=dispatch_current,.count=count,.key=key,.resource=resource,.row_status=status,
    .value_status=value_status,.apply=dispatch_apply};
__attribute__((noinline)) x70_qfn_child *qfn_fixture_catalog_storage(void)
{ return qfn_fixture_q_catalog_children; }
extern void *volatile qfn_fixture_exports[];
void qfn_fixture_init(void)
{
    (void)qfn_fixture_exports[0];
    if (fixture_function_inputs()) {qfn_fixture_init_status=1;return;}
    static X70_SHARED struct x70_mod_setting_state prefix_state;
    x70_qfn_node stock=*(x70_qfn_node *)0xa9c77c;
    stock.children_18=(x70_qfn_child *)0xa9f210;
    stock.records_1c=(x70_qfn_record *)0xa809e4;
    qfn_fixture_q_choice_node=*(x70_qfn_node *)0xa8f0cc;
    /* Different linked-image registration order, with the same saved name. */
    if (qfn_fixture_prefix)
        (x70_mod_setting_register)(&qfn_fixture_setting,&prefix_state,&qfn_fixture_setting);
    qfn_fixture_init_status=x70_mod_setting_register(&dispatch_setting)!=0;
    qfn_fixture_runtime_id=x70_mod_setting_id_for_owner(&dispatch_setting);
    qfn_fixture_node.id_8=qfn_fixture_q_choice_node.id_8=qfn_fixture_runtime_id;
    qfn_fixture_q_choice_node.children_18=qfn_fixture_choices;
    qfn_fixture_q_choice_node.records_1c=qfn_fixture_q_values;
    qfn_fixture_binding.name=x70_action_name(FM_READ_LEGACY_ACTION(QFN_FIXTURE_RANGE));
    qfn_fixture_init_status|=(x70_qfn_register(&qfn_fixture_binding)!=0)<<1;
    dispatch_setting.row_key=x70_qfn_q_key(214,&dispatch_setting);
    qfn_fixture_init_status|=(x70_mod_setting_choices(qfn_fixture_runtime_id,qfn_fixture_choices,qfn_fixture_values,5,0)!=4)<<2;
    qfn_fixture_init_status|=(x70_qfn_choice_records(qfn_fixture_runtime_id,qfn_fixture_q_values,4)!=4)<<3;
    qfn_fixture_init_status|=(x70_qfn_q_codes((const struct s4_setting_code_row *)0xa72404,
        214,qfn_fixture_q_codes,256)!=215)<<4;
    qfn_fixture_init_status|=(x70_qfn_q_catalog(&stock,214,qfn_fixture_catalog_storage(),
        qfn_fixture_q_catalog_records,50)!=30)<<5;
}
FM_ON(FM_BootSettings, qfn_fixture_init);
void qfn_fixture_init_with_prefix(void) {qfn_fixture_prefix=1;qfn_fixture_init();}
void qfn_fixture_disable(unsigned int disabled) {qfn_fixture_disabled=disabled;}
unsigned int qfn_fixture_q_title_address(void)
{return (unsigned int)&qfn_fixture_binding.q_title_resource;}
unsigned int qfn_fixture_owner_address(void)
{return (unsigned int)qfn_fixture_binding.owner;}
unsigned int qfn_fixture_parent_setting_address(void)
{return (unsigned int)&dispatch_setting.parent_setting;}
const struct fujimod_action *qfn_fixture_action(void)
{return x70_qfn_action_for_setting(qfn_fixture_runtime_id);}
static struct x70_mod_setting qfn_fixture_second_setting;
static struct x70_mod_setting_state qfn_fixture_second_state;
static struct x70_qfn_binding qfn_fixture_second_binding;
static x70_qfn_node qfn_fixture_second_choices, qfn_fixture_second_popup;
unsigned int qfn_fixture_register_second(void)
{
    qfn_fixture_second_setting=qfn_fixture_setting;
    if ((x70_mod_setting_register)(&qfn_fixture_second_setting,
            &qfn_fixture_second_state,&qfn_fixture_second_setting)) return 0;
    unsigned int id=x70_mod_setting_id_for_owner(&qfn_fixture_second_setting);
    qfn_fixture_second_choices=qfn_fixture_q_choice_node;
    qfn_fixture_second_popup=qfn_fixture_node;
    qfn_fixture_second_choices.id_8=qfn_fixture_second_popup.id_8=id;
    qfn_fixture_second_binding=qfn_fixture_binding;
    qfn_fixture_second_binding.owner=&qfn_fixture_second_setting;
    qfn_fixture_second_binding.name=x70_action_name(FM_READ_LEGACY_ACTION(QFN_FIXTURE_SECOND_RANGE));
    qfn_fixture_second_binding.choices=&qfn_fixture_second_choices;
    qfn_fixture_second_binding.popup=&qfn_fixture_second_popup;
    qfn_fixture_second_binding.tile=X70_QFN_NO_TILE;
    return x70_qfn_register(&qfn_fixture_second_binding) ? 0 : id;
}
/* Retain DriverHarness entry points even before production dispatch wiring. */
X70_SHARED void *volatile qfn_fixture_exports[]={
    action_count,action_key,action_index,action_current,action_allowed,action_name,
    qfn_fixture_disable,qfn_fixture_init_with_prefix,x70_qfn_context,x70_qfn_snapshot,x70_qfn_assign,x70_qfn_assign_volatile,x70_qfn_assigned,x70_qfn_fn_assignment_read,
    x70_qfn_assign_name,x70_qfn_assigned_name,x70_qfn_q_assign_name,x70_qfn_q_assigned_name,
    x70_qfn_choice_records,x70_qfn_q_codes,x70_qfn_q_catalog,x70_qfn_q_key,x70_qfn_q_assign,x70_qfn_q_assigned,x70_qfn_fn_choices,qfn_fixture_current,qfn_fixture_apply,
    qfn_fixture_open,qfn_fixture_close,qfn_fixture_snapshot,qfn_fixture_q_title_address,qfn_fixture_owner_address,
    qfn_fixture_parent_setting_address,
    qfn_fixture_register_second,x70_qfn_q_edit_begin,x70_qfn_q_edit_end,
    qfn_fixture_action,qfn_fixture_fn_codes};

/* Verified fixture data bindings, X70 1.10 only; production layout fields
 * and dispatch ownership are recorded in QFN.md before enablement. */
FM_HOOK_WORD((unsigned int)&ui_setting_code_tables[5],qfn_fixture_q_codes,0xa72404, FM_PHASE_STARTUP);
FM_HOOK_WORD(0xa9c77c+0x18,qfn_fixture_q_catalog_children,0xa9f210, FM_PHASE_STARTUP);
WALKTHROUGH_QFN_CONTAINER(qfn_fixture_catalog,0xa9c77c,qfn_fixture_q_catalog_children,1,qfn_fixture_init);
FM_HOOK_WORD(0xa9c77c+0x1c,qfn_fixture_q_catalog_records,0xa809e4, FM_PHASE_MAIN);
