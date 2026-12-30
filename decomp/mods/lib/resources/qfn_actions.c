/* Q/Fn action provider over registered mod settings. */
#include "api.h"
#include "x70_qfn.h"
#include "../menu/include/x70_menu.h"
#include "x70_action_resources.h"
#include "string.h"

static const struct x70_qfn_binding *binding_for(
    const struct fujimod_action *action)
{ return (const struct x70_qfn_binding *)action; }

static unsigned int qfn_count(const struct fujimod_action *action)
{
    const struct x70_qfn_binding *binding=binding_for(action);
    const struct x70_mod_setting *setting;
    unsigned int index, width, count=0;
    if (!binding->choices || !binding->setting ||
        !binding->setting->count || !binding->setting->key) return 0;
    setting=binding->setting;
    width=setting->count(setting->context);
    for (index=0; index<width; ++index)
        if (setting->key(setting->context,index)!=X70_MOD_VALUE_BLANK) ++count;
    return count;
}

static unsigned int qfn_key(const struct fujimod_action *action,
                            unsigned int index)
{
    const struct x70_qfn_binding *binding=binding_for(action);
    const struct x70_mod_setting *setting;
    unsigned int i, width, key;
    if (!binding->choices || !binding->setting ||
        !binding->setting->count || !binding->setting->key)
        return ACTION_VALUE_NONE;
    setting=binding->setting;
    width=setting->count(setting->context);
    for (i=0; i<width; ++i) {
        key=setting->key(setting->context,i);
        if (key!=X70_MOD_VALUE_BLANK && !index--) return key;
    }
    return ACTION_VALUE_NONE;
}

static int setting_index_for_key(const struct x70_qfn_binding *binding,
                                 unsigned int key)
{
    const struct x70_mod_setting *setting=binding->setting;
    unsigned int index, width;
    if (!binding->choices || !setting || !setting->count || !setting->key ||
        key==X70_MOD_VALUE_BLANK) return -1;
    width=setting->count(setting->context);
    for (index=0; index<width; ++index)
        if (setting->key(setting->context,index)==key) return (int)index;
    return -1;
}

static unsigned int qfn_current(const struct fujimod_action *action)
{
    const struct x70_qfn_binding *binding=binding_for(action);
    const struct x70_mod_setting *setting=binding->setting;
    unsigned int key;
    if (!binding->choices || !setting || !setting->current) return ACTION_VALUE_NONE;
    key=setting->current(setting->context);
    return setting_index_for_key(binding,key)>=0 ? key : ACTION_VALUE_NONE;
}

static int qfn_allowed(const struct fujimod_action *action, unsigned int key)
{
    const struct x70_mod_setting *setting=binding_for(action)->setting;
    return setting_index_for_key(binding_for(action),key)>=0 &&
        (!setting->row_status || setting->row_status(setting->context)<2) &&
        (!setting->value_status || setting->value_status(setting->context,key)<2);
}

static void qfn_apply(const struct fujimod_action *action, unsigned int key)
{
    const struct x70_mod_setting *setting=binding_for(action)->setting;
    setting->apply(setting->context,key);
}

static const struct x70_menu_record *popup_record(
    const struct x70_qfn_binding *binding, unsigned int key)
{
    const struct x70_menu_node *popup;
    unsigned int index, count;
    if (!binding->choices || !binding->setting || !binding->popup ||
        !binding->setting->count || !binding->setting->key) return 0;
    popup=(const struct x70_menu_node *)binding->popup;
    if (!popup->children_18 || !popup->records_1c) return 0;
    count=binding->setting->count(binding->setting->context);
    for (index=0; index<count; ++index)
        if ((unsigned int)popup->children_18[index].key==key)
            return &popup->records_1c[index];
    return 0;
}

static void qfn_caption(const struct fujimod_action *action, unsigned int key,
                        char *out, unsigned int capacity)
{
    const struct x70_menu_record *record=popup_record(binding_for(action),key);
    const char *caption;
    unsigned int length, copied;
    if (!out || !capacity) return;
    out[0]=0;
    if (!record) return;
    caption=x70_action_resource_caption((unsigned int)record->word[1],1);
    length=(unsigned int)strlen(caption);
    copied=length<capacity-1 ? length : capacity-1;
    while (copied && ((unsigned char)caption[copied]&0xc0)==0x80) --copied;
    if (copied) memcpy(out,caption,copied);
    out[copied]=0;
}

static unsigned int qfn_artwork(const struct fujimod_action *action,
                                unsigned int key)
{
    const struct x70_qfn_binding *binding=binding_for(action);
    const struct x70_mod_setting *setting=binding->setting;
    int setting_index;
    unsigned int artwork;
    if (!setting || !setting->resource ||
        (setting_index=setting_index_for_key(binding,key))<0)
        return 0;
    artwork=x70_action_resource_artwork(setting->resource(setting->context,
        (unsigned int)setting_index));
    if (!artwork && binding->q_value_extra)
        artwork=x70_action_resource_artwork(binding->q_value_extra(setting->context,
            (unsigned int)setting_index));
    return artwork;
}

static char key_buffer[16];
static const char *qfn_name(const struct fujimod_action *action,
                            unsigned int key)
{
    const struct x70_qfn_binding *binding=binding_for(action);
    const char *name=binding->value_name ?
        binding->value_name(binding->setting->context,key) : 0;
    char reversed[12];
    unsigned int digits=0, used=0;
    if (name) return name;
    do {
        reversed[digits++]=(char)('0'+key%10);
        key/=10;
    } while (key && digits<sizeof reversed);
    while (digits) key_buffer[used++]=reversed[--digits];
    key_buffer[used]=0;
    return key_buffer;
}

static unsigned int qfn_named(const struct fujimod_action *action,
                              const char *name)
{
    const struct x70_qfn_binding *binding=binding_for(action);
    const struct x70_mod_setting *setting=binding->setting;
    char requested[64];
    unsigned int index, width, key, length=0;
    if (!name || !binding->choices || !setting || !setting->count || !setting->key)
        return ACTION_VALUE_NONE;
    while (name[length] && length+1<sizeof requested) {
        requested[length]=name[length];
        ++length;
    }
    if (name[length]) return ACTION_VALUE_NONE;
    requested[length]=0;
    width=setting->count(setting->context);
    for (index=0; index<width; ++index) {
        key=setting->key(setting->context,index);
        if (key!=X70_MOD_VALUE_BLANK && !strcmp(qfn_name(action,key),requested))
            return key;
    }
    return ACTION_VALUE_NONE;
}

static const char *qfn_label(const struct fujimod_action *action)
{ return x70_action_resource_caption(binding_for(action)->label,0); }

const struct fujimod_action_ops x70_qfn_action_ops={
    qfn_count, qfn_key, qfn_current, qfn_allowed, qfn_apply,
    qfn_caption, qfn_artwork, qfn_name, qfn_named, qfn_label
};
