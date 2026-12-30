#include "api.h"
#include "fm_action_declare.h"
#include "fm_action_artwork.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fm_menu_events.h"
#include "x70_qfn_native.h"
X70_SHARED int declared_calls, declared_value, declared_disabled, declared_init_status;
X70_SHARED int declared_q_value;
X70_SHARED int declared_option_calls;
static unsigned int declared_option_keys[2]={17,93};
static int declared_option_revision;
static void activate(uint32_t item) { (void)item; ++declared_calls; }
static int enabled(uint32_t item) { (void)item; return !declared_disabled; }
static const struct FM_ActionChoiceDeclaration options[]={{"LOW",17,0,"low"},{"HIGH",93,0,"high"}};
static int read_q_choice(uint32_t item) { (void)item; return declared_q_value; }
static enum FM_Result write_q_choice(uint32_t item,int value)
{ (void)item; declared_q_value=value; return FM_Result_DONE; }
static int q_choice_count(uint32_t item) { (void)item; return 2; }
static void q_choice_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    const char *caption=declared_option_revision ? (index ? "TALL" : "WIDE") :
        (index ? "HIGH" : "LOW");
    unsigned int at;
    (void)item;
    ++declared_option_calls;
    out->key=declared_option_keys[index];
    out->allowed=true;
    out->caption.resource=0;
    for (at=0;at+1<sizeof out->caption.utf8 && caption[at];++at)
        out->caption.utf8[at]=caption[at];
    out->caption.utf8[at]=0;
    out->name=declared_option_revision ? (index ? "tall" : "wide") :
        (index ? "high" : "low");
    out->artwork=(struct FM_Icon){FM_IconKind_ARTWORK,
        declared_option_revision ? (index ? 0x888u : 0x777u) : (index ? 0x222u : 0x111u)};
    out->q_artwork=(struct FM_Icon){FM_IconKind_ARTWORK,
        declared_option_revision ? (index ? 0xaaa : 0x999u) : (index ? 0x444u : 0x333u)};
}
FM_ACTION(raw_view,.label="DECLARED COMMAND",.run=activate,.enabled=enabled,.assign=FM_ASSIGN_FN,.fn_after=5);
FM_ACTION(digital_focal_length,.label="DECLARED CHOICE",.value=&declared_value,FM_CHOICES(options),.assign=FM_ASSIGN_FN);
FM_ACTION(surround_view,.label="DECLARED Q CHOICE",.read=read_q_choice,.write=write_q_choice,
    .count=q_choice_count,.option=q_choice_option,.option_limit=2,.assign=FM_ASSIGN_FN|FM_ASSIGN_Q);
extern const struct FM_ActionDecl FM_actionDecl_surround_view;
FM_ACTION_ARTWORK(declared_action_artwork[])={
    {&FM_actionDecl_surround_view,0,FM_ARTWORK_MENU,0x555},
    {&FM_actionDecl_surround_view,0,FM_ARTWORK_Q,0x666}
};
static void init(void) { declared_value=17; declared_q_value=17; declared_init_status=x70_qfn_native_bind(); }
FM_ON(FM_BootBackground,init);
const void *declared_owner(unsigned int choice)
{
    const struct x70_qfn_binding *b=x70_qfn_binding_named(choice==2 ? "surround_view" :
        choice ? "digital_focal_length" : "raw_view");
    return b ? b->owner : 0;
}
unsigned int declared_setting(unsigned int choice)
{ return x70_mod_setting_id_for_owner(declared_owner(choice)); }
unsigned int declared_q_node_address(void)
{
    const struct x70_qfn_binding *b=x70_qfn_binding_named("surround_view");
    return b ? (unsigned int)b->choices : 0;
}
unsigned int declared_fn_node_address(void)
{
    const struct x70_qfn_binding *b=x70_qfn_binding_named("surround_view");
    return b ? (unsigned int)b->popup : 0;
}
unsigned int declared_q_title_resource(void)
{
    const struct x70_qfn_binding *b=x70_qfn_binding_named("surround_view");
    return b ? b->q_title_resource : 0;
}
unsigned int declared_assignment_label_resource(void)
{
    const struct x70_qfn_binding *b=x70_qfn_binding_named("surround_view");
    return b ? b->assignment_label : 0;
}
void declared_disable(void) { declared_disabled=1; }
void declared_revise_options(void)
{
    declared_option_keys[0]=71;
    declared_option_keys[1]=31;
    declared_option_revision=1;
    declared_q_value=31;
    FM_MenuChanged_emit();
}
void declared_set_q_value(int value) { declared_q_value=value; }
int declared_prepare_fn(void)
{
    const struct x70_qfn_binding *binding=x70_qfn_binding_named("surround_view");
    extern int x70_qfn_fn_frontend_prepare(const struct x70_qfn_binding *);
    return binding ? x70_qfn_fn_frontend_prepare(binding) : -1;
}
X70_TOOL_ENTRY(declared_owner);
X70_TOOL_ENTRY(declared_setting);
X70_TOOL_ENTRY(declared_q_node_address);
X70_TOOL_ENTRY(declared_fn_node_address);
X70_TOOL_ENTRY(declared_q_title_resource);
X70_TOOL_ENTRY(declared_assignment_label_resource);
X70_TOOL_ENTRY(declared_disable);
X70_TOOL_ENTRY(declared_revise_options);
X70_TOOL_ENTRY(declared_set_q_value);
X70_TOOL_ENTRY(declared_prepare_fn);
X70_TOOL_ENTRY(x70_qfn_assign);
X70_TOOL_ENTRY(x70_qfn_fn_key);
X70_TOOL_ENTRY(x70_qfn_q_key);
X70_TOOL_ENTRY(x70_qfn_q_assign);
X70_TOOL_ENTRY(x70_qfn_fn_assignment_read);
X70_TOOL_ENTRY(x70_qfn_fn_request);
X70_TOOL_ENTRY(x70_mod_setting_input);
X70_TOOL_ENTRY(x70_mod_setting_current);
X70_TOOL_ENTRY(x70_qfn_context);
X70_TOOL_ENTRY(x70_qfn_apply);
