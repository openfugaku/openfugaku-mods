/* Stock actions own their value semantics; Q/Fn owns selection and acceptance. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "stock_actions.h"
#include "fm_stock_action_facts.h"
#include "fm_stock_settings_exr2_popup.h"
#include "qfn_stock_artwork_facts.generated.h"
#include "qfn_stock_selection.generated.h"
#include "x70_action_resources.h"
#include "x70_menu.h"
#include "x70_resources.h"
#include "x70_stock_actions.h"
#include "x70_stock_captions.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_settings_exr2_record_mode.h"
#include "ui/record/ui_input_settings.h"
#include "native_state_target.h"
#include "stock_catalog.h"
#include "x70_menu_types.h"
#include "string.h"
#if X70MOD_INPUT_RECORD_MODE_WIDTH != 32 || X70MOD_INPUT_RECORD_MODE_SHIFT != 0
#error "Stock ISO current requires a checked word-sized record mode"
#endif
X70_SHARED static const struct x70_stock_action_provider *providers[16];
X70_SHARED static struct x70_stock_action_override *overrides;
static struct x70_stock_action_override *override_for(unsigned int setting)
{
    struct x70_stock_action_override *entry;
    for(entry=overrides;entry;entry=entry->next)if(entry->setting==setting)return entry;
    return 0;
}
static const struct fujimod_action_ops *override_ops(unsigned int setting)
{
    struct x70_stock_action_override *entry=override_for(setting);
    return entry ? entry->ops:0;
}

static unsigned int iso_auto_artwork(unsigned int setting, unsigned int key)
{
    /* Fuji's generic AUTO (UI_ISO_AUTO), distinct from AUTO1–3, has the
     * question-mark placeholder in the Q/Fn record. Use stock's AUTO icon. */
    return setting == FM_STOCK_SETTING_ISO && key == 0 ? FM_STOCK_ISO_AUTO_ARTWORK : 0;
}

unsigned int x70_stock_action_column_resource(unsigned int setting,unsigned int key)
{
    struct x70_stock_action_override *entry=override_for(setting);
    return entry && entry->column_resource ? entry->column_resource(key) : iso_auto_artwork(setting,key);
}
void x70_stock_action_tile_value(unsigned int setting,unsigned int key,struct x70_menu_qtile_value *value)
{
    struct x70_stock_action_override *entry=override_for(setting);
    if (entry && entry->tile_value) {
        entry->tile_value(key,value);
        return;
    }
    unsigned int artwork = iso_auto_artwork(setting, key);
    if (artwork) value->primary = artwork;
}
static const struct x70_stock_action_provider *provider(unsigned int setting)
{
    unsigned int i;
    for (i=0; i<16 && providers[i]; ++i)
        if (providers[i]->setting == setting) return providers[i];
    return 0;
}
const struct x70_stock_action_provider *x70_stock_action_provider_for(unsigned int setting)
{ return provider(setting); }
int x70_stock_action_register(const struct x70_stock_action_provider *value)
{
    unsigned int i;
    if (!value || !value->current || !value->apply || provider(value->setting) || override_ops(value->setting)) return -1;
    for (i=0; i<16; ++i) if (!providers[i]) { providers[i]=value; return 0; }
    return -1;
}

int x70_stock_action_override_register(struct x70_stock_action_override *value)
{
    const struct fujimod_action_ops *ops=value ? value->ops:0;
    if(!value || !value->setting || !ops || !ops->count || !ops->key || !ops->current ||
       !ops->allowed || !ops->apply || !ops->caption || !ops->artwork ||
       !ops->name || !ops->named || !ops->label || provider(value->setting) || override_ops(value->setting))return -22;
    value->next=overrides;overrides=value;
    return 0;
}

static unsigned int mf_assist_current(void)
{ return ui_setting_current_value(FM_STOCK_SETTING_MF_ASSIST_AND_PEAKING); }

static void mf_assist_apply(unsigned int key)
{
    ui_apply_setting(FM_STOCK_SETTING_MF_ASSIST_AND_PEAKING,key);
}

static const struct x70_stock_action_provider mf_assist_provider = {
    FM_STOCK_SETTING_MF_ASSIST_AND_PEAKING, mf_assist_current, mf_assist_apply
};

static void register_mf_assist_provider(void)
{ (void)x70_stock_action_register(&mf_assist_provider); }
FM_ON(FM_BootScreenOn, register_mf_assist_provider);

static int option_count(const struct qfn_stock_action *a)
{
    int count;
    if (!a->popup_children || !a->popup_records) return (int)a->count;
    /* The descriptor's count is the table's live choice count, generated
     * with the table. Reading it here avoids rescanning stock's list for
     * every key and caption. */
    if (a->count) return (int)a->count;
    count=FM_StockSettingsExr2_popupCount(a->popup_children,a->popup_records,0,0);
    return count;
}
static int option(const struct qfn_stock_action *a, unsigned int index,
                  struct qfn_stock_value *out)
{
    if (a->popup_children && a->popup_records) {
        struct FM_StockSettingsExr2PopupChoice live;
        int count=a->count ? (int)a->count : option_count(a);
        if (count<=0 || index>=(unsigned int)count ||
            FM_StockSettingsExr2_popupReadAtCached(a->popup_children,a->popup_records,
                0,0,(unsigned int)count,0,index,&live)!=1)
            return 0;
        *out=(struct qfn_stock_value){
            .key=live.key, .caption=live.caption, .primary=live.primary,
            .secondary=live.secondary, .apply_key=live.key
        };
        /* A mod's own text in the table stays. */
        if (a->setting==FM_QFN_STOCK_TELECONVERTER && !x70_text_id(live.caption))
            out->caption=x70_teleconverter_caption(live.key,ui_input_settings.lens_conv_setting==1);
        return 1;
    }
    if (index>=a->count || !a->values) return 0;
    *out=a->values[index];
    return 1;
}
static char key_buffer[16];
static const char *number_text(int value)
{
    char reversed[12];
    unsigned int magnitude, digits=0, used=0;
    int negative=value<0;
    magnitude=negative ? 0u-(unsigned int)value : (unsigned int)value;
    do {
        reversed[digits++]=(char)('0'+magnitude%10);
        magnitude/=10;
    } while (magnitude);
    if (negative) key_buffer[used++]='-';
    while (digits) key_buffer[used++]=reversed[--digits];
    key_buffer[used]=0;
    return key_buffer;
}
static int literal(unsigned int resource)
{
    return x70_stock_caption_is_string(resource,QFN_STOCK_LAST_CAPTION,QFN_STOCK_LITERAL_LIMIT,x70_text_id(resource));
}
static const char *caption(unsigned int resource, const char *fallback)
{
    if (!resource) return fallback;
    /* 0xff000000 resources are compositor artwork IDs, not text addresses or
     * resource captions. Returning an empty caption lets callers use the
     * artwork path instead of reading unrelated memory as a string. */
    if ((resource & 0xffff0000u) == 0xff000000u) return "";
    if (literal(resource)) return (const char *)resource;
    return x70_action_resource_caption(resource, 1);
}
unsigned int qfn_stock_menu_current(const struct qfn_stock_action *a)
{ return ui_setting_current_value(a->setting); }

unsigned int qfn_stock_current(const struct qfn_stock_action *a)
{
    const struct x70_stock_action_provider *p=provider(a->setting);
    return p ? p->current() : qfn_stock_menu_current(a);
}
unsigned int qfn_stock_iso_current(const struct qfn_stock_action *a)
{
    (void)a;
    /* Input ISO collapses AUTO1/2/3 to metering codes. Stock's ISO picker
     * reads the mode's saved ISO selection to retain those three choices. */
    return ui_read_available_iso_profile_code(*(const unsigned int *)((const char *)&ui_input_settings+X70MOD_INPUT_RECORD_MODE_OFFSET));
}
unsigned int qfn_stock_drive_current(const struct qfn_stock_action *a)
{
    unsigned int key=uicom_map_setting_code(a->setting,ui_setting_get_current_profile_value_forward(a->setting,0),1,0);
    unsigned int i;
    for (i=0;i<a->count;++i) {
        const struct qfn_stock_value *v=&a->values[i];
        if (v->apply_key==key && (!v->mode_setting || ui_setting_current_value(v->mode_setting)==v->mode_key))
            return v->key;
    }
    return ACTION_VALUE_NONE;
}
void qfn_stock_apply(const struct qfn_stock_action *a, unsigned int key)
{
    const struct qfn_stock_value *value=0;
    unsigned int i;
    int execution_mode=(*(volatile int *)FUJIMOD_NATIVE_EXECUTION_MODE_ADDRESS);
    if (a->popup_children && a->popup_records) {
        struct qfn_stock_value live;
        int count=option_count(a), found=0;
        if (count<0) return;
        for (i=0;i<(unsigned int)count;++i)
            if (option(a,i,&live) && live.key==key) { found=1; break; }
        if (!found) return;
        {
            const struct x70_stock_action_provider *p=provider(a->setting);
            if (p) p->apply(key);
            else ui_apply_setting(a->setting,key);
        }
        return;
    }
    if (!a->values) return;
    for (i=0;i<a->count;++i) if (a->values[i].key==key) value=&a->values[i];
    if (!value) return;
    {
        const struct x70_stock_action_provider *p=provider(a->setting);
        if (p) {
            p->apply(key);
            return;
        }
    }
    if (value->flag) {
        for (i=0;i<a->count;++i) ui_setting_mode_flag_clear(a->values[i].flag);
        ui_setting_mode_flag_set(value->flag);
        /* Stock position changes use absolute mode, unlike numeric delta
         * edits. The surrounding Q/Fn execution context remains its own. */
        (*(volatile int *)FUJIMOD_NATIVE_EXECUTION_MODE_ADDRESS)=1;
    }
    if (value->mode_setting) ui_apply_setting(value->mode_setting,value->mode_key);
    ui_apply_setting(a->setting,value->apply_key);
    if (value->flag) (*(volatile int *)FUJIMOD_NATIVE_EXECUTION_MODE_ADDRESS)=execution_mode;
}
unsigned int qfn_stock_dial_current(const struct qfn_stock_action *a)
{
    unsigned int i;
    for (i=0;i<a->count;++i)
        if (ui_setting_mode_flag_is_set(a->values[i].flag)) return a->values[i].key;
    return ACTION_VALUE_NONE;
}
void qfn_stock_drive_apply(const struct qfn_stock_action *a, unsigned int key)
{
    unsigned int i;
    const struct qfn_stock_value *value=0;
    for (i=0;i<a->count;++i) if (a->values[i].key==key) value=&a->values[i];
    if (!value) return;
    if (value->mode_setting) ui_apply_setting(value->mode_setting,value->mode_key);
    else {
        ui_setting_set_current_profile_value_forward(a->setting,uicom_map_setting_code(a->setting,value->apply_key,0,1),0);
        FM_StockSettingsExr2_prepareRecordMode();
    }
}
const struct fujimod_action *qfn_stock_action_for_setting(unsigned int setting)
{
    unsigned int index;
    for (index=0; index<qfn_stock_action_count; ++index)
        if (qfn_stock_actions[index].setting==setting &&
            qfn_stock_actions[index].popup_children && qfn_stock_actions[index].popup_records)
            return &qfn_stock_actions[index].action;
    for (index=0; index<qfn_stock_popup_action_count; ++index)
        if (qfn_stock_popup_actions[index].setting==setting)
            return &qfn_stock_popup_actions[index].action;
    for (index=0; index<qfn_stock_action_count; ++index)
        if (qfn_stock_actions[index].setting==setting)
            return &qfn_stock_actions[index].action;
    return 0;
}

static const struct qfn_stock_action *descriptor(const struct fujimod_action *action)
{ return (const struct qfn_stock_action *)action; }

unsigned int qfn_stock_count(const struct qfn_stock_action *a)
{
    int count;
    if (!a) return 0;
    count=option_count(a);
    return count<0 ? 0u : (unsigned int)count;
}

unsigned int qfn_stock_key(const struct qfn_stock_action *a, unsigned int index)
{
    struct qfn_stock_value value;
    /* A search reads every key: the choices' captions and artwork stay unread. */
    if (FM_STOCK_POPUP_RECORD_BYTES && a && a->popup_children && a->popup_records)
        return index<qfn_stock_count(a) ? (unsigned int)a->popup_children[index].key : ACTION_VALUE_NONE;
    return a && option(a,index,&value) ? value.key : ACTION_VALUE_NONE;
}

int qfn_stock_index(const struct qfn_stock_action *a, unsigned int key)
{
    unsigned int index, count=qfn_stock_count(a);
    for (index=0; index<count; ++index)
        if (qfn_stock_key(a,index)==key) return (int)index;
    return -1;
}

unsigned int qfn_stock_selected(const struct qfn_stock_action *a)
{
    unsigned int key;
    if (!a || !a->current) return ACTION_VALUE_NONE;
    key=a->current(a);
    return qfn_stock_index(a,key)>=0 ? key : ACTION_VALUE_NONE;
}

static int allowed_at(const struct qfn_stock_action *a, int index)
{
    struct qfn_stock_value value;
    if (index<0 || !option(a,(unsigned int)index,&value)) return 0;
    if (value.flag) return 1;
    if (value.mode_setting)
        return ui_setting_availability(value.mode_setting,value.mode_key)<2;
    return ui_setting_availability(a->setting,value.apply_key)<2;
}

int qfn_stock_allowed(const struct qfn_stock_action *a, unsigned int key)
{
    return a && allowed_at(a,qfn_stock_index(a,key));
}

void qfn_stock_commit(const struct qfn_stock_action *a, unsigned int key)
{
    if (!a || !a->apply) return;
    a->apply(a,key);
    ui_input_swap_state(0);
}

static unsigned int stock_count(const struct fujimod_action *action)
{ return action ? qfn_stock_count(descriptor(action)) : 0u; }

static unsigned int stock_key(const struct fujimod_action *action,
                              unsigned int index)
{ return action ? qfn_stock_key(descriptor(action),index) : ACTION_VALUE_NONE; }

static unsigned int stock_current(const struct fujimod_action *action)
{
    const struct qfn_stock_action *a=descriptor(action);
    unsigned int key;
    if (!action || !a->current) return ACTION_VALUE_NONE;
    key=a->current(a);
    return qfn_stock_index(descriptor(action),key)>=0 ? key : ACTION_VALUE_NONE;
}

static int stock_allowed(const struct fujimod_action *action, unsigned int key)
{ return action && allowed_at(descriptor(action),qfn_stock_index(descriptor(action),key)); }

void qfn_stock_menu_apply(const struct qfn_stock_action *a, unsigned int key)
{
    struct qfn_stock_value live;
    int count;
    unsigned int i;
    if (!a || !a->popup_children || !a->popup_records || (count=option_count(a))<0) return;
    for (i=0;i<(unsigned int)count;++i)
        if (option(a,i,&live) && live.key==key) break;
    if (i==(unsigned int)count) return;
    ui_apply_setting(a->setting,key);
    ui_input_swap_state(0);
    /* MF ASSIST's stock setter marks REC category 13 for publication. */
    if (a->setting==FM_STOCK_SETTING_MF_ASSIST_AND_PEAKING) ui_apply_record_params_after_avout();
}

static void stock_apply(const struct fujimod_action *action, unsigned int key)
{ if (action) qfn_stock_commit(descriptor(action),key); }

static void stock_caption(const struct fujimod_action *action, unsigned int key,
                          char *out, unsigned int capacity)
{
    const struct qfn_stock_action *a=descriptor(action);
    struct qfn_stock_value value;
    const char *text;
    int display, index;
    unsigned int length=0;
    if (!out || !capacity) return;
    out[0]=0;
    if (!action || (index=qfn_stock_index(descriptor(action),key))<0 ||
        !option(a,(unsigned int)index,&value)) return;
    if (value.text) text=value.text;
    else if (value.caption) text=caption(value.caption,
        value.name ? value.name : number_text((int)value.key));
    else if (a->popup_children && FM_StockSettingsExr2_codeNumber(a->setting,value.key,&display)) text=number_text(display);
    else text=value.name ? value.name : number_text((int)value.key);
    while (length+1<capacity && text[length]) ++length;
    while (length && ((unsigned char)text[length]&0xc0u)==0x80u) --length;
    memcpy(out,text,length);
    out[length]=0;
}

static unsigned int stock_raw_artwork(const struct fujimod_action *action,
                                      unsigned int key)
{
    const struct qfn_stock_action *a=descriptor(action);
    struct qfn_stock_value value;
    int index;
    if (!action || (index=qfn_stock_index(descriptor(action),key))<0 ||
        !option(a,(unsigned int)index,&value)) return 0;
    if (value.primary) return value.primary;
    if (a->popup_children && a->popup_records)
        return (unsigned int)a->popup_records[index].word[0];
    return value.secondary;
}

static unsigned int stock_artwork(const struct fujimod_action *action,
                                  unsigned int key)
{ return x70_action_resource_artwork(stock_raw_artwork(action,key)); }

static const char *stock_label(const struct fujimod_action *action)
{
    return x70_action_resource_caption(descriptor(action)->label, 0);
}

static const char *stock_name(const struct fujimod_action *action,
                              unsigned int key)
{
    const struct qfn_stock_action *a=descriptor(action);
    struct qfn_stock_value value;
    int index;
    if (!action || (index=qfn_stock_index(descriptor(action),key))<0 ||
        !option(a,(unsigned int)index,&value)) return 0;
    return a->popup_children ? number_text((int)key) : value.name;
}

static unsigned int stock_named(const struct fujimod_action *action,
                                const char *name)
{
    unsigned int index;
    if (!name) return ACTION_VALUE_NONE;
    for (index=0; index<stock_count(action); ++index) {
        unsigned int key=stock_key(action,index);
        const char *candidate=stock_name(action,key);
        if (candidate && !strcmp(candidate,name)) return key;
    }
    return ACTION_VALUE_NONE;
}

unsigned int qfn_stock_resource(const struct qfn_stock_action *a,
                                unsigned int key)
{
    struct qfn_stock_value value;
    int index;
    if (!a || (index=qfn_stock_index(a,key))<0 ||
        !option(a,(unsigned int)index,&value)) return 0;
    /* Fn keeps this id from its first read, but these captions change with the
     * lens: the choice's label, read on every draw, names them instead. */
    if (a->setting==FM_QFN_STOCK_TELECONVERTER && !x70_text_id(value.caption)) return 0;
    return value.text || !value.caption || literal(value.caption) ? 0 : value.caption;
}

const struct fujimod_action_ops x70_stock_action_native_ops={
    stock_count, stock_key, stock_current, stock_allowed, stock_apply,
    stock_caption, stock_artwork, stock_name, stock_named, stock_label
};

static const struct fujimod_action_ops *action_ops(const struct fujimod_action *action)
{
    const struct fujimod_action_ops *ops=action ? override_ops(descriptor(action)->setting):0;
    return ops ? ops:&x70_stock_action_native_ops;
}
#define NOARG(type,name) static type overridden_##name(const struct fujimod_action *a) \
    {return action_ops(a)->name(a);}
#define ONEARG(type,name,argtype) static type overridden_##name(const struct fujimod_action *a,argtype value) \
    {return action_ops(a)->name(a,value);}
NOARG(unsigned int,count)
ONEARG(unsigned int,key,unsigned int)
NOARG(unsigned int,current)
ONEARG(int,allowed,unsigned int)
ONEARG(unsigned int,artwork,unsigned int)
ONEARG(const char *,name,unsigned int)
ONEARG(unsigned int,named,const char *)
NOARG(const char *,label)
#undef ONEARG
#undef NOARG
static void overridden_apply(const struct fujimod_action *a,unsigned int key)
{action_ops(a)->apply(a,key);}
static void overridden_caption(const struct fujimod_action *a,unsigned int key,char *out,unsigned int capacity)
{action_ops(a)->caption(a,key,out,capacity);}
const struct fujimod_action_ops qfn_stock_action_ops={
    overridden_count,overridden_key,overridden_current,overridden_allowed,overridden_apply,
    overridden_caption,overridden_artwork,overridden_name,overridden_named,overridden_label
};
