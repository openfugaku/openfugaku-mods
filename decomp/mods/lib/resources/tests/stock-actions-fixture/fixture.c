#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_qfn_native.h"
#include "fm_stock_settings_exr2_popup.h"
#include "../../qfn-stock-menu/stock_menu.h"
#include "x70_stock_actions.h"
#include "fujimod_actions.h"
#include "string.h"
struct qfn_stock_action;
extern unsigned int qfn_stock_iso_current(const struct qfn_stock_action *);
unsigned int stock_action_lookup_contract(void);
unsigned int stock_popup_action_compare(
    const struct x70_qfn_binding *, const struct x70_menu_child *,
    const struct x70_menu_record *, const struct x70_menu_child *,
    const struct x70_menu_record *, unsigned int, unsigned int);
X70_SHARED const void *volatile stock_actions_exports[] = {
    FM_StockSettingsExr2_popupCount, FM_StockSettingsExr2_popupRead, FM_StockSettingsExr2_popupReadAt,
    qfn_stock_binding_for_setting,
    qfn_stock_field_groups, &qfn_stock_field_group_count,
    stock_popup_action_compare,
    stock_action_lookup_contract,
    x70_stock_action_register, x70_qfn_assign, x70_qfn_q_assign, x70_qfn_assigned, x70_qfn_q_assigned,
    x70_qfn_context, x70_qfn_fn_assignment_read, x70_qfn_fn_key, x70_qfn_q_key,
    x70_mod_setting_id_for_owner, x70_mod_setting_current, x70_mod_setting_apply
};

X70_SHARED int stock_provider_invalid_status;
static void retain_provider_api(void)
{
    (void)stock_actions_exports[0];
    stock_provider_invalid_status=x70_stock_action_register(0);
}
FM_ON(FM_BootSettings, retain_provider_api);

static unsigned int lookup_keys, lookup_counts, lookup_resource_index;
static unsigned int lookup_count(void *context)
{ (void)context; ++lookup_counts; return 64; }
static unsigned int lookup_key(void *context, unsigned int index)
{ (void)context; ++lookup_keys; return index ? index*3 : X70_MOD_VALUE_BLANK; }
static unsigned int lookup_current(void *context)
{ (void)context; return 189; }
static unsigned int lookup_resource(void *context, unsigned int index)
{ (void)context; lookup_resource_index=index; return 0; }

unsigned int stock_action_lookup_contract(void)
{
    struct x70_mod_setting setting={
        .count=lookup_count, .key=lookup_key, .current=lookup_current,
        .resource=lookup_resource
    };
    struct x70_qfn_binding binding={
        .action={.ops=&x70_qfn_action_ops}, .setting=&setting,
        .choices=(const x70_qfn_node *)&setting
    };
    unsigned int status=0;
    lookup_keys=lookup_counts=0;
    lookup_resource_index=ACTION_VALUE_NONE;
    if (action_current(&binding.action)!=189) status|=1;
    if (!action_allowed(&binding.action,189) ||
        action_allowed(&binding.action,X70_MOD_VALUE_BLANK) ||
        action_allowed(&binding.action,ACTION_VALUE_NONE)) status|=2;
    if (action_artwork(&binding.action,189)!=0 || lookup_resource_index!=63)
        status|=4;
    if (lookup_counts>4 || lookup_keys>4*64) status|=8;
    lookup_keys=lookup_counts=0;
    if (action_named(&binding.action,"189")!=189) status|=16;
    if (lookup_counts!=1 || lookup_keys!=64) status|=32;
    lookup_keys=lookup_counts=0;
    if (action_named(&binding.action,"190")!=ACTION_VALUE_NONE) status|=64;
    if (lookup_counts!=1 || lookup_keys!=64) status|=128;
    lookup_keys=lookup_counts=0;
    if (action_named(&binding.action,action_name(&binding.action,189))!=189)
        status|=256;
    if (lookup_counts!=1 || lookup_keys!=64) status|=512;
    return status;
}

struct stock_popup_reference {
    const struct x70_menu_child *children;
    const struct x70_menu_record *records;
    const struct x70_menu_child *q_children;
    const struct x70_menu_record *q_records;
    unsigned int count;
};

static unsigned int reference_count(void *context)
{ return ((const struct stock_popup_reference *)context)->count; }

static unsigned int reference_key(void *context, unsigned int index)
{
    const struct stock_popup_reference *reference=context;
    return index<reference->count ? (unsigned int)reference->children[index].key : ACTION_VALUE_NONE;
}

static unsigned int reference_artwork(const struct stock_popup_reference *reference,
                                      unsigned int index, unsigned int word)
{
    unsigned int index_q, key;
    if (index>=reference->count || !reference->q_children || !reference->q_records)
        return 0;
    key=(unsigned int)reference->children[index].key;
    for (index_q=0;index_q<FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT;++index_q) {
        if ((unsigned int)reference->q_children[index_q].key==X70_MENU_CHILD_END_KEY)
            return 0;
        if ((unsigned int)reference->q_children[index_q].key==key)
            return (unsigned int)reference->q_records[index_q].word[word];
    }
    return 0;
}

static unsigned int reference_resource(void *context, unsigned int index)
{ return reference_artwork(context,index,0); }

static unsigned int reference_secondary(void *context, unsigned int index)
{ return reference_artwork(context,index,1); }

unsigned int stock_popup_action_compare(
    const struct x70_qfn_binding *action,
    const struct x70_menu_child *children,
    const struct x70_menu_record *records,
    const struct x70_menu_child *q_children,
    const struct x70_menu_record *q_records,
    unsigned int first, unsigned int capacity)
{
    struct stock_popup_reference reference;
    struct x70_mod_setting reference_setting;
    struct x70_qfn_binding reference_action;
    struct x70_menu_node reference_popup;
    char actual_caption[385], expected_caption[385];
    unsigned int actual_count, index, end, status=0;
    unsigned int expected_current=ACTION_VALUE_NONE;
    int stock_current;

    if (!action || !action->setting || !children || !records) return 0xffffffffu;
    for (actual_count=0;actual_count<=FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT;++actual_count)
        if ((unsigned int)children[actual_count].key==X70_MENU_CHILD_END_KEY) break;
    if (actual_count>FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT) return 0xffffffffu;
    reference=(struct stock_popup_reference){
        children,records,q_children,q_records,actual_count
    };
    reference_setting=*action->setting;
    reference_setting.context=&reference;
    reference_setting.count=reference_count;
    reference_setting.key=reference_key;
    reference_setting.resource=reference_resource;
    reference_action=*action;
    reference_action.setting=&reference_setting;
    reference_action.q_value_extra=reference_secondary;
    reference_popup=(struct x70_menu_node){
        .id_8=(int)action->setting->id,
        .children_18=(struct x70_menu_child *)children,
        .records_1c=(struct x70_menu_record *)records
    };
    reference_action.popup=(const x70_qfn_node *)&reference_popup;
    reference_action.choices=(const x70_qfn_node *)&reference_popup;

    stock_current=action->setting->id==0x1d9u ?
        (int)qfn_stock_iso_current(0) :
        (int)ui_setting_current_value(action->setting->id);
    if (first==0) {
        if (action_count(&action->action)!=actual_count) status|=1u;
        for (index=0;index<actual_count;++index)
            if ((unsigned int)children[index].key==(unsigned int)stock_current)
                expected_current=(unsigned int)stock_current;
    }
    if (first>actual_count) return 0xffffffffu;
    end=first+capacity;
    if (end<first || end>actual_count) end=actual_count;
    for (index=first;index<end;++index) {
        unsigned int key=(unsigned int)children[index].key;
        if (action_key(&action->action,index)!=key) status|=2u;
        action_caption(&action->action,key,actual_caption,sizeof actual_caption);
        action_caption(&reference_action.action,key,expected_caption,sizeof expected_caption);
        if (strcmp(actual_caption,expected_caption)) status|=4u;
        if (action_artwork(&action->action,key)!=
            action_artwork(&reference_action.action,key)) status|=8u;
    }
    if (first==0 && action_current(&action->action)!=expected_current) status|=16u;
    return status;
}
