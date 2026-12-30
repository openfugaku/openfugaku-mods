#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_qfn_native.h"
#include "x70_menu.h"
#include "x70_function_slots.h"
#include "qfn_native_target.h"
#include "ui/record/frame_policy.h"

extern struct x70_menu_binding x70_menu_shooting;
extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int fn_fixture_value=1,fn_fixture_commits,fn_fixture_disabled,fn_fixture_status;
X70_SHARED unsigned int fn_fixture_id,fn_fixture_assignment_id;
X70_SHARED struct x70_menu_node fn_fixture_popup,fn_fixture_q_choices,fn_fixture_assignment_node;
X70_SHARED struct x70_menu_record fn_fixture_q_records[4],fn_fixture_assignment_records[63];
X70_SHARED struct x70_menu_child fn_fixture_assignment_children[64],fn_fixture_button_children[9];
X70_SHARED struct x70_qfn_fn_assignment_view fn_fixture_assignment;
static void changed(int value) {(void)value;++fn_fixture_commits;}
static int visible(const struct x70_menu_item *item) {(void)item;return !fn_fixture_disabled;}
static const struct x70_setting_choice options[]={{"LOW",0},{"MID",1},{"HIGH",2},{0,0}};
X70_MENU_ITEM(fn_fixture_declaration, VALUE)={.q_assignable=1,.qtile_value=x70_menu_qtile_choice_text,.parent=&ui_shooting_menu_node,.key=0xe1,
    .label="MOD RANGE",.choices=options,.value=(int *)&fn_fixture_value,.changed=changed,.visible=visible};
X70_TEXT_RESOURCE(fn_fixture_label)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="MOD RANGE"};
const char fn_fixture_name[]="aspect_ratio";
X70_SHARED struct x70_qfn_menu_binding fn_fixture_adapter;
extern void *volatile fn_fixture_exports[];
#define SLOT_FIELD(index, field) __builtin_offsetof(settings_controls_function_t,field),
static const unsigned short function_fields[]={QFN_NATIVE_FUNCTION_FIELDS(SLOT_FIELD)};
#undef SLOT_FIELD
void fn_fixture_init(void)
{
    struct x70_menu_node *popup;
    unsigned int i;
    (void)fn_fixture_exports[0];
    fn_fixture_status|=(x70_qfn_function_slots_register(function_fields,QFN_NATIVE_FN_BUTTONS)!=0)<<7;
    /* Idempotent binding also supports isolated DriverHarness init; in the
     * full board the library's early init has already built this declaration. */
    if (!x70_menu_item_node(&fn_fixture_declaration)) x70_menu_bind(&x70_menu_shooting);
    popup=(struct x70_menu_node *)x70_menu_item_node(&fn_fixture_declaration);
    if (!popup) {fn_fixture_status=1;return;}
    fn_fixture_id=x70_menu_item_setting(&fn_fixture_declaration);
    fn_fixture_popup=*popup;
    fn_fixture_q_choices=*popup;fn_fixture_q_choices.index_0=0xad;
    fn_fixture_q_choices.records_1c=fn_fixture_q_records;
    fn_fixture_status|=(X70_QFN_ACTION_WITH_TILE(ASPECT_RATIO,fn_fixture_adapter,fn_fixture_declaration,0,
        fn_fixture_label,fn_fixture_q_records,4,X70_QFN_ASSIGN_BOTH)!=0)<<3;
    fn_fixture_status|=(x70_qfn_native_bind()!=0)<<5;
    fn_fixture_assignment_id=x70_qfn_native_assignment_node.id_8;
    fn_fixture_status|=(x70_qfn_assign_name(5,fn_fixture_name)!=0)<<6;
}
FM_ON(FM_BootSettings, fn_fixture_init);
void fn_fixture_selector(unsigned int selector) {frame_policy.operation=selector;}
void fn_fixture_disable(unsigned int disabled) {fn_fixture_disabled=disabled;}
void fn_fixture_assignment_clear(void) {x70_qfn_assign(5,0);}
X70_SHARED void *volatile fn_fixture_exports[]={fn_fixture_selector,fn_fixture_assignment_clear,fn_fixture_disable,
    x70_qfn_native_q_assignment_binding,x70_qfn_replace_stock,
    x70_qfn_q_assign,x70_qfn_q_assigned,x70_qfn_fn_assignment_read,x70_qfn_fn_request,x70_qfn_assign,x70_qfn_assigned,
    x70_qfn_assigned_name,x70_mod_setting_current,x70_mod_setting_apply,x70_mod_setting_input};
