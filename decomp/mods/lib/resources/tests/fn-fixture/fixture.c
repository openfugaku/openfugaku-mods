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

X70_SHARED unsigned int fn_fixture_value=1,fn_fixture_commits,fn_fixture_disabled,fn_fixture_status;
X70_SHARED unsigned int fn_fixture_id,fn_fixture_assignment_id;
X70_SHARED x70_qfn_node fn_fixture_parent,fn_fixture_popup,fn_fixture_q_choices;
X70_SHARED x70_qfn_child fn_fixture_parent_children[2],fn_fixture_values[4],fn_fixture_assignment_children[64];
X70_SHARED x70_qfn_record fn_fixture_parent_records[1],fn_fixture_records[3],fn_fixture_q_records[3],fn_fixture_assignment_records[63];
X70_SHARED x70_qfn_node fn_fixture_assignment_node;
X70_SHARED x70_qfn_child fn_fixture_button_children[9];
X70_SHARED struct x70_qfn_fn_assignment_view fn_fixture_assignment;
X70_TEXT_RESOURCE(fn_fixture_label)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="MOD RANGE"};
X70_TEXT_RESOURCE(fn_fixture_names[3])={
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="LOW"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="MID"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="HIGH"}};
static unsigned int current(void *p) {(void)p;return fn_fixture_value;}
static unsigned int count(void *p) {(void)p;return 3;}
static unsigned int key(void *p,unsigned int i) {(void)p;return i;}
static unsigned int resource(void *p,unsigned int i) {(void)p;return (unsigned int)&fn_fixture_names[i];}
static int status(void *p) {(void)p;return fn_fixture_disabled?2:0;}
static void apply(void *p,unsigned int k) {(void)p;fn_fixture_value=k;++fn_fixture_commits;}
const struct x70_mod_setting fn_fixture_setting={.current=current,.count=count,.key=key,
    .resource=resource,.row_status=status,.apply=apply};
static unsigned int parent_current(void *p) {(void)p;return 0;}
static unsigned int parent_count(void *p) {(void)p;return 1;}
static unsigned int parent_resource(void *p,unsigned int i) {(void)p;(void)i;return (unsigned int)&fn_fixture_label;}
static void parent_apply(void *p,unsigned int k) {(void)p;(void)k;}
static struct x70_mod_setting parent_setting={.current=parent_current,.count=parent_count,
    .key=key,.resource=parent_resource,.apply=parent_apply};
struct x70_qfn_binding fn_fixture_binding={.owner=&fn_fixture_setting,
    .setting=&fn_fixture_setting,.tile=X70_QFN_NO_TILE,.assignments=X70_QFN_ASSIGN_BOTH,.label=(unsigned int)&fn_fixture_label,
    .choices=&fn_fixture_q_choices,.popup=&fn_fixture_popup};
__attribute__((noinline)) x70_qfn_child *fn_fixture_button_storage(void)
{ return fn_fixture_button_children; }
extern void *volatile fn_fixture_exports[];
void fn_fixture_init(void)
{
    (void)fn_fixture_exports[0];
    if (fixture_function_inputs()) {fn_fixture_status=1;return;}
    static X70_SHARED struct x70_mod_setting_state parent_state,target_state;
    unsigned int i;
    fn_fixture_status=(x70_mod_setting_register)(&fn_fixture_setting,&target_state,&fn_fixture_setting)!=0;
    fn_fixture_status|=((x70_mod_setting_register)(&parent_setting,&parent_state,&parent_setting)!=0)<<1;
    fn_fixture_id=x70_mod_setting_id_for_owner(&fn_fixture_setting);
    fn_fixture_parent=(x70_qfn_node){.index_0=0xa5,.id_8=x70_mod_setting_id_for_owner(&parent_setting),
        .value_c=6,.children_18=fn_fixture_parent_children,.records_1c=fn_fixture_parent_records,.value_20=0xa5};
    fn_fixture_popup=*(x70_qfn_node *)0xa7d0d0; /* complete native Fn value-list shape */
    fn_fixture_popup.index_0=0xa5;fn_fixture_popup.id_8=fn_fixture_id;
    fn_fixture_popup.parent_14=&fn_fixture_parent;fn_fixture_popup.value_20=0xa5;
    fn_fixture_popup.children_18=fn_fixture_values;fn_fixture_popup.records_1c=fn_fixture_records;
    fn_fixture_q_choices=fn_fixture_popup;fn_fixture_q_choices.index_0=0xad;
    fn_fixture_q_choices.records_1c=fn_fixture_q_records;
    fn_fixture_parent_children[0]=(x70_qfn_child){0,&fn_fixture_popup};
    fn_fixture_parent_children[1]=(x70_qfn_child){X70_QFN_CHILD_END_KEY,0};
    fn_fixture_parent_records[0].word[0]=fn_fixture_parent_records[0].word[1]=(unsigned int)&fn_fixture_label;
    fn_fixture_status|=(x70_mod_setting_choices(fn_fixture_id,fn_fixture_values,fn_fixture_records,4,0)!=3)<<2;
    fn_fixture_binding.name=x70_action_name(FM_READ_LEGACY_ACTION(FN_FIXTURE_RANGE));
    fn_fixture_status|=(x70_qfn_register(&fn_fixture_binding)!=0)<<3;
    fn_fixture_status|=(x70_qfn_choice_records(fn_fixture_id,fn_fixture_q_records,3)!=3)<<4;
    fn_fixture_status|=(x70_qfn_fn_assignment_view(&fn_fixture_assignment,(x70_qfn_node *)0xa95d4c,
        &fn_fixture_assignment_node,fn_fixture_assignment_children,fn_fixture_assignment_records,64,47)!=25)<<5;
    fn_fixture_assignment_id=x70_mod_setting_id_for_owner(&fn_fixture_assignment);
    x70_qfn_child *buttons=fn_fixture_button_storage();
    for (i=0;i<8;++i) buttons[i]=(x70_qfn_child){i,&fn_fixture_assignment_node};
    buttons[8]=(x70_qfn_child){X70_QFN_CHILD_END_KEY,0};
    fn_fixture_status|=(x70_qfn_assign_name(5,fn_fixture_binding.name)!=0)<<6;
}
FM_ON(FM_BootSettings, fn_fixture_init);
void fn_fixture_selector(unsigned int selector) {frame_policy.operation=selector;}
void fn_fixture_disable(unsigned int disabled) {fn_fixture_disabled=disabled;}
void fn_fixture_assignment_clear(void) {x70_qfn_assign(5,0);}
/* Data admission only; ordinary row and Fn alias share the same popup buffers
 * and id. Stock assignment rows keep their complete original records. */
FM_HOOK_WORD((unsigned int)&menu_tree_roots[0xa5],&fn_fixture_parent,0, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)&menu_tree_roots[0x2b],&fn_fixture_assignment_node,0xa95d4c, FM_PHASE_STARTUP);
FM_HOOK_WORD(0xa7d6e4+0x18,fn_fixture_button_children,0xa7ce64, FM_PHASE_STARTUP);
WALKTHROUGH_QFN_CONTAINER(fn_fixture_buttons,0xa7d6e4,fn_fixture_button_children,2,fn_fixture_init);
X70_SHARED void *volatile fn_fixture_exports[]={fn_fixture_selector,fn_fixture_assignment_clear,fn_fixture_disable,
    x70_qfn_fn_assignment_read,x70_qfn_fn_request,x70_qfn_assign,x70_qfn_assigned,
    x70_qfn_assigned_name,x70_mod_setting_current,x70_mod_setting_apply,x70_mod_setting_input};
