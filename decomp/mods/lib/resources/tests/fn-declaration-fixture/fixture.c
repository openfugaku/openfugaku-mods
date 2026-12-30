#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "../function_input_fixture.h"
#include "x70_qfn_native.h"
#include "x70_menu.h"
#include "ui/record/frame_policy.h"

extern struct x70_menu_binding x70_menu_shooting;
extern struct x70_menu_node ui_shooting_menu_node;
#ifdef FN_COLUMN_FIXTURE
#define FN_FIXTURE_CHOICES 8
X70_SHARED unsigned int fn_fixture_value=0;
#else
#define FN_FIXTURE_CHOICES 3
X70_SHARED unsigned int fn_fixture_value=1;
#endif
X70_SHARED unsigned int fn_fixture_commits,fn_fixture_disabled,fn_fixture_status,fn_fixture_columns;
X70_SHARED unsigned int fn_fixture_id,fn_fixture_assignment_id;
X70_SHARED struct x70_menu_node fn_fixture_popup;
X70_SHARED struct x70_menu_record fn_fixture_q_records[FN_FIXTURE_CHOICES+1];
static void changed(int value) {(void)value;++fn_fixture_commits;}
static int visible(const struct x70_menu_item *item) {(void)item;return !fn_fixture_disabled;}
#ifdef FN_COLUMN_FIXTURE
static const struct x70_setting_choice options[]={{"Kodachrome 64",0},{"Warm Color",1},
    {"Soft Color",2},{"Bright Color",3},{"Neutral Color",4},{"Deep Color",5},{"Cool Color",6},{"BASE",7},{0,0}};
static const char *const names[]={"Kodachrome 64","Warm Color","Soft Color","Bright Color",
    "Neutral Color","Deep Color","Cool Color","BASE"};
#else
static const struct x70_setting_choice options[]={{"LOW",0},{"MID",1},{"HIGH",2},{0,0}};
#endif
X70_TEXT_RESOURCE(fn_fixture_base)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="BASE"};
X70_TEXT_RESOURCE(fn_fixture_blank)={.magic=X70_TEXT_RESOURCE_MAGIC,.text=""};
X70_SHARED unsigned int fn_fixture_column_keys[FN_FIXTURE_CHOICES+1],fn_fixture_column_calls;
static unsigned int column_resource(const struct x70_menu_item *item,unsigned int key)
{
    (void)item;
    if (!fn_fixture_columns) return 0;
    if (fn_fixture_column_calls < FN_FIXTURE_CHOICES+1)
        fn_fixture_column_keys[fn_fixture_column_calls]=key;
    ++fn_fixture_column_calls;
    if (key==X70_MOD_VALUE_BLANK) return (unsigned int)&fn_fixture_blank;
    if (key==FN_FIXTURE_CHOICES-1) return (unsigned int)&fn_fixture_base;
    return X70_MENU_BITMAP(0x3e2+key);
}
X70_MENU_ITEM(fn_fixture_declaration, VALUE)={.q_assignable=1,.qtile_value=x70_menu_qtile_choice_text,.parent=&ui_shooting_menu_node,.key=0xe1,
    .label="MOD RANGE",.choices=options,.value=(int *)&fn_fixture_value,.changed=changed,.visible=visible,
#ifdef FN_COLUMN_FIXTURE
    .choice_labels=names,
#endif
    .fn_column_resource=column_resource};
X70_TEXT_RESOURCE(fn_fixture_label)={.magic=X70_TEXT_RESOURCE_MAGIC,
#ifdef FN_COLUMN_FIXTURE
    .text="SELECT CUSTOM SETTING"
#else
    .text="MOD RANGE"
#endif
};
const char fn_fixture_name[]="aspect_ratio";
X70_SHARED struct x70_qfn_menu_binding fn_fixture_adapter;
extern void *volatile fn_fixture_exports[];
void fn_fixture_init(void)
{
    (void)fn_fixture_exports[0];
    if (fixture_function_inputs()) {fn_fixture_status=1;return;}
    struct x70_menu_node *popup;
#ifdef FN_COLUMN_FIXTURE
    fn_fixture_columns=1;
#endif
    /* Idempotent binding also supports isolated DriverHarness init; in the
     * full board the library's early init has already built this declaration. */
    if (!x70_menu_item_node(&fn_fixture_declaration)) x70_menu_bind(&x70_menu_shooting);
    popup=(struct x70_menu_node *)x70_menu_item_node(&fn_fixture_declaration);
    if (!popup) {fn_fixture_status=1;return;}
    fn_fixture_id=x70_menu_item_setting(&fn_fixture_declaration);
    fn_fixture_popup=*popup;
    fn_fixture_status|=(X70_QFN_ACTION(ASPECT_RATIO,fn_fixture_adapter,fn_fixture_declaration,
        fn_fixture_label,fn_fixture_q_records,FN_FIXTURE_CHOICES+1,X70_QFN_ASSIGN_BOTH)!=0)<<3;
    /* Use the same constructor and checked container metadata as consumers. */
    fn_fixture_status|=(x70_qfn_native_bind()!=0)<<5;
    fn_fixture_assignment_id=x70_qfn_native_assignment_node.id_8;
    fn_fixture_status|=(x70_qfn_assign_name(5,fn_fixture_name)!=0)<<6;
}
FM_ON(FM_BootSettings, fn_fixture_init);
void fn_fixture_selector(unsigned int selector) {frame_policy.operation=selector;}
void fn_fixture_disable(unsigned int disabled) {fn_fixture_disabled=disabled;}
void fn_fixture_assignment_clear(void) {x70_qfn_assign(5,0);}
void fn_fixture_enable_columns(unsigned int enabled)
{fn_fixture_columns=enabled;fn_fixture_column_calls=0;}
unsigned int fn_fixture_clobber_stack(void)
{
    volatile unsigned char bytes[2048];
    unsigned int i, sum=0;
    for (i=0;i<sizeof(bytes);++i) bytes[i]=(unsigned char)(i^0xa5);
    for (i=0;i<sizeof(bytes);++i) sum+=bytes[i];
    return sum;
}
X70_SHARED void *volatile fn_fixture_exports[]={fn_fixture_selector,fn_fixture_assignment_clear,fn_fixture_disable,fn_fixture_enable_columns,fn_fixture_clobber_stack,
    x70_qfn_fn_assignment_read,x70_qfn_fn_request,x70_qfn_assign,x70_qfn_assigned,
    x70_qfn_assigned_name,x70_mod_setting_current,x70_mod_setting_apply,x70_mod_setting_input};
