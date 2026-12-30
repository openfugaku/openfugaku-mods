/* Q/Fn-specific adapters over the stock action descriptors. */
#include "api.h"
#include "stock_menu.h"
#include "fm_stock_settings_exr2_popup.h"
#include "fujimod_actions.h"
#include "x70_stock_actions.h"
#include "stock_catalog.h"
#include "fm_critical_sections.h"

/* A popup's node, setting and binding are filled on its first lookup and keep
 * their addresses from then on. The node is the setting's context. The
 * binding's setting pointer marks the entry filled: one task at a time fills an
 * entry and stores that pointer last, after a barrier, so a task that reads it
 * also sees everything it points to. */
struct qfn_stock_popup_adapter {
    struct x70_menu_node popup;
    struct x70_mod_setting setting;
    struct x70_qfn_binding binding;
};

X70_SHARED static struct qfn_stock_popup_adapter popup_adapters[QFN_STOCK_POPUP_COUNT];
X70_SHARED int qfn_stock_status;
X70_SHARED static FM_CriticalLock popup_fill_lock;

static const struct x70_mod_setting *popup_filled(const struct qfn_stock_popup_adapter *adapter)
{ return *(const struct x70_mod_setting *const volatile *)&adapter->binding.setting; }

static const struct qfn_stock_menu_popup_source *popup_source_for_setting(unsigned int setting)
{
    unsigned int index;
    for (index=0; index<qfn_stock_menu_popup_source_count; ++index)
        if (qfn_stock_menu_popup_sources[index].setting==setting)
            return &qfn_stock_menu_popup_sources[index];
    return 0;
}

static int popup_choice(const struct x70_menu_node *node, unsigned int index,
                        struct FM_StockSettingsExr2PopupChoice *choice)
{
    return FM_StockSettingsExr2_popupReadAtCached(node->children_18, node->records_1c,
        (const void *)(unsigned int)node->value_c, (const void *)(unsigned int)node->value_10,
        (unsigned int)node->index_0, (unsigned int)node->value_4, index, choice);
}

static int source_choice(const struct qfn_stock_menu_popup_source *source, unsigned int index,
                         struct FM_StockSettingsExr2PopupChoice *choice)
{
    return FM_StockSettingsExr2_popupReadAtCached(source->children, source->records,
        source->q_children, source->q_records, source->count, source->q_count, index, choice);
}

static unsigned int popup_current(void *context)
{
    const struct x70_menu_node *node=context;
    unsigned int setting=(unsigned int)node->id_8;
    const struct x70_stock_action_provider *provider=x70_stock_action_provider_for(setting);
    return provider ? provider->current() : ui_setting_current_value(setting);
}

static unsigned int popup_count(void *context)
{ return (unsigned int)((const struct x70_menu_node *)context)->index_0; }

static unsigned int popup_key(void *context, unsigned int index)
{
    struct FM_StockSettingsExr2PopupChoice choice;
    return popup_choice(context,index,&choice)==1 ? choice.key : X70_MOD_VALUE_NONE;
}

static unsigned int popup_resource(void *context, unsigned int index)
{
    struct FM_StockSettingsExr2PopupChoice choice;
    return popup_choice(context,index,&choice)==1 ? choice.primary : 0;
}

static unsigned int popup_secondary(void *context, unsigned int index)
{
    struct FM_StockSettingsExr2PopupChoice choice;
    return popup_choice(context,index,&choice)==1 ? choice.secondary : 0;
}

static int popup_value_status(void *context, unsigned int key)
{
    const struct x70_menu_node *node=context;
    return ui_setting_availability((unsigned int)node->id_8,key);
}

static void popup_apply(void *context, unsigned int key)
{
    const struct x70_menu_node *node=context;
    unsigned int setting=(unsigned int)node->id_8;
    const struct x70_stock_action_provider *provider=x70_stock_action_provider_for(setting);
    if (provider) provider->apply(key);
    else ui_apply_setting(setting,key);
}

static const struct x70_mod_setting popup_setting_ops = {
    .current=popup_current, .count=popup_count, .key=popup_key,
    .resource=popup_resource, .value_status=popup_value_status,
    .apply=popup_apply
};

const struct x70_qfn_binding *qfn_stock_menu_popup_binding_for_setting(unsigned int setting)
{
    const struct qfn_stock_menu_popup_source *source=popup_source_for_setting(setting);
    struct qfn_stock_popup_adapter *adapter;
    const struct fujimod_action *stock_action;
    FM_CriticalToken token;
    if (!source) return 0;
    adapter=&popup_adapters[source-qfn_stock_menu_popup_sources];
    if (popup_filled(adapter)) return &adapter->binding;
    token=FM_Critical_lock(&popup_fill_lock);
    if (popup_filled(adapter)) {
        FM_Critical_unlock(&popup_fill_lock, token);
        return &adapter->binding;
    }
    adapter->popup=(struct x70_menu_node){
        .index_0=(int)source->count, .value_4=(int)source->q_count, .id_8=(int)source->setting,
        .parent_14=(struct x70_menu_node *)source->popup,
        .children_18=(struct x70_menu_child *)source->children,
        .records_1c=(struct x70_menu_record *)source->records,
        .value_c=(int)(unsigned int)source->q_children,
        .value_10=(int)(unsigned int)source->q_records
    };
    adapter->setting=popup_setting_ops;
    adapter->setting.id=setting;
    adapter->setting.context=&adapter->popup;
    stock_action=qfn_stock_action_for_setting(setting);
    adapter->binding=(struct x70_qfn_binding){
        .action={.ops=&x70_qfn_action_ops,
            .directional=stock_action ? stock_action->directional : 0},
        .owner=(const void *)source->popup,
        .choices=(const x70_qfn_node *)&adapter->popup,
        .popup=(const x70_qfn_node *)&adapter->popup,
        .q_value_extra=popup_secondary
    };
    FM_Critical_publish();
    *(const struct x70_mod_setting *volatile *)&adapter->binding.setting=&adapter->setting;
    FM_Critical_unlock(&popup_fill_lock, token);
    return &adapter->binding;
}

static const struct qfn_stock_action *item_descriptor(const struct x70_menu_item *item)
{ return &qfn_stock_actions[item->context]; }

static const struct fujimod_action *item_action(const struct x70_menu_item *item)
{ return &item_descriptor(item)->action; }

static void action_q_artwork(unsigned int setting,
                             const void **children,
                             const void **records)
{
    unsigned int index;
    *children=0;
    *records=0;
    for (index=0;index<qfn_stock_menu_action_artwork_count;++index) {
        const struct qfn_stock_menu_action_artwork *source=&qfn_stock_menu_action_artwork[index];
        if (source->setting==setting) {
            *children=source->q_children;
            *records=source->q_records;
            return;
        }
    }
}

static unsigned int menu_count(const struct x70_menu_item *item)
{ return action_count(item_action(item)); }

static const char *menu_label(const struct x70_menu_item *item, unsigned int index)
{
    const struct fujimod_action *action=item_action(item);
    static char label[385];
    action_caption(action,action_key(action,index),label,sizeof label);
    return label[0] ? label : item->label;
}

static int menu_current(const struct x70_menu_item *item)
{
    const struct fujimod_action *action=item_action(item);
    return action_index(action,action_current(action));
}

static int menu_allowed(const struct x70_menu_item *item, unsigned int index)
{
    const struct fujimod_action *action=item_action(item);
    unsigned int key=action_key(action,index);
    return key!=ACTION_VALUE_NONE && action_allowed(action,key);
}

static void menu_apply(const struct x70_menu_item *item, unsigned int index)
{
    const struct fujimod_action *action=item_action(item);
    action_apply(action,action_key(action,index));
}

const struct x70_menu_choices qfn_stock_menu_choices = {
    .count=menu_count, .label=menu_label, .current=menu_current,
    .apply=menu_apply, .allowed=menu_allowed
};

const char *qfn_stock_menu_label(const struct x70_menu_item *item)
{
    const char *label=action_label(item_action(item));
    return label && label[0] ? label : item->label;
}

unsigned int qfn_stock_menu_resource(const struct x70_menu_item *item,
                                     unsigned int index)
{ return qfn_stock_resource(item_descriptor(item),action_key(item_action(item),index)); }

const char *qfn_stock_menu_value_name(void *context, unsigned int key)
{
    const struct x70_qfn_menu_binding *adapter=context;
    return action_name(item_action(adapter->item),action_key(item_action(adapter->item),key));
}

int qfn_stock_menu_choice(void *context, unsigned int index,
                          struct x70_qfn_stock_choice *out)
{
    const struct x70_qfn_menu_binding *adapter=context;
    const struct qfn_stock_action *action=item_descriptor(adapter->item);
    unsigned int key=action_key(&action->action,index);
    if (key==ACTION_VALUE_NONE) return 0;
    out->setting=action->setting;
    out->key=key;
    return 1;
}

void qfn_stock_menu_tile(const struct x70_menu_item *item, unsigned int index,
                         struct x70_menu_qtile_value *value)
{
    const struct qfn_stock_action *action=item_descriptor(item);
    value->primary=value->secondary=0;
    x70_stock_action_tile_value(action->setting,action_key(&action->action,index),value);
    if(value->primary)return;
    if (action->popup_children && action->popup_records) {
        const struct qfn_stock_menu_popup_source *source=popup_source_for_setting(action->setting);
        struct FM_StockSettingsExr2PopupChoice live;
        const void *q_children;
        const void *q_records;
        action_q_artwork(action->setting,&q_children,&q_records);
        if (source && source_choice(source,index,&live)==1) {
            value->primary=live.primary;
            value->secondary=live.secondary;
        }
        if (!value->primary && q_children && q_records) {
            if (FM_StockSettingsExr2_popupReadAt(action->popup_children,action->popup_records,
                    q_children,q_records,index,&live)==1) {
                value->primary=live.primary;
                value->secondary=live.secondary;
            }
        }
    } else if (index<action->count && action->values) {
        if (action->values[index].primary)
            value->primary=action->values[index].primary;
        value->secondary=action->values[index].secondary;
    }
    if (!value->primary) value->primary=x70_menu_choice_resource(item,index);
}

unsigned int qfn_stock_menu_column(const struct x70_menu_item *item,
                                   unsigned int index)
{
    const struct qfn_stock_action *action=item_descriptor(item);
    unsigned int resource=x70_stock_action_column_resource(action->setting,action_key(&action->action,index));
    if(resource)return resource;
    if (action->popup_children && action->popup_records) {
        const struct qfn_stock_menu_popup_source *source=popup_source_for_setting(action->setting);
        struct FM_StockSettingsExr2PopupChoice live;
        const void *q_children;
        const void *q_records;
        action_q_artwork(action->setting,&q_children,&q_records);
        if (source && source_choice(source,index,&live)==1)
            resource=live.primary;
        if (!resource && q_children && q_records) {
            if (FM_StockSettingsExr2_popupReadAt(action->popup_children,action->popup_records,
                    q_children,q_records,index,&live)==1)
                resource=live.primary;
        }
    } else if (index<action->count && action->values) {
        resource=action->values[index].primary;
    }
    return resource ? resource : x70_menu_choice_resource(item,index);
}
