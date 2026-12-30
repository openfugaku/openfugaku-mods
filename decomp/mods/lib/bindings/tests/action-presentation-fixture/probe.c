#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "fujimod_binding_actions.h"
#include "fujimod_actions.h"
#include "x70_menu.h"
#include "x70_qfn.h"

static const struct x70_menu_node *popup(const struct x70_qfn_binding *action)
{
    return action ? (const struct x70_menu_node *)action->popup : 0;
}

static int popup_position(const struct x70_qfn_binding *action, unsigned int index)
{
    const struct x70_menu_node *node = popup(action);
    const struct x70_mod_setting *setting = action ? action->setting : 0;
    unsigned int i, count;
    if (!node || !node->children_18 || !setting || !setting->count)
        return -1;
    count = setting->count(setting->context);
    for (i = 0; i < count; ++i) {
        if ((unsigned int)node->children_18[i].key == X70_MOD_VALUE_BLANK)
            continue;
        if (!index--)
            return (int)i;
    }
    return -1;
}

unsigned int bindings_presentation_popup_id(const struct x70_qfn_binding *action)
{
    const struct x70_menu_node *node = popup(action);
    return node ? (unsigned int)node->id_8 : 0;
}

unsigned int bindings_presentation_popup_count(const struct x70_qfn_binding *action)
{
    const struct x70_menu_node *node = popup(action);
    unsigned int index, count = 0;
    if (!node || !node->children_18) return 0;
    for (index = 0; index < X70_QFN_MAX_VALUES; ++index) {
        unsigned int key = (unsigned int)node->children_18[index].key;
        if (key == X70_MENU_CHILD_END_KEY) return count;
        if (key != X70_MOD_VALUE_BLANK) ++count;
    }
    return X70_QFN_MAX_VALUES;
}

unsigned int bindings_presentation_popup_key(const struct x70_qfn_binding *action,
                                              unsigned int index)
{
    const struct x70_menu_node *node = popup(action);
    int position = popup_position(action, index);
    return node && position >= 0 ? (unsigned int)node->children_18[position].key : 0xffffffffu;
}

unsigned int bindings_presentation_popup_resource(const struct x70_qfn_binding *action,
                                                   unsigned int index, unsigned int word)
{
    const struct x70_menu_node *node = popup(action);
    int position = popup_position(action, index);
    return node && node->records_1c && position >= 0 && word < 8 ?
        (unsigned int)node->records_1c[position].word[word] : 0;
}

unsigned int bindings_presentation_choice_resource(const struct x70_qfn_binding *action,
                                                    unsigned int key, unsigned int word)
{
    const struct x70_menu_node *node = action ? (const struct x70_menu_node *)action->choices : 0;
    const struct x70_mod_setting *setting = action ? action->setting : 0;
    unsigned int index, count;
    if (!node || !node->records_1c || !setting || !setting->count || !setting->key || word >= 8)
        return 0;
    count = setting->count(setting->context);
    for (index = 0; index < count; ++index)
        if (setting->key(setting->context, index) == key)
            return (unsigned int)node->records_1c[index].word[word];
    return 0;
}

static void keep_presentation_probes(void)
{
    volatile unsigned int result;
    result = bindings_presentation_popup_id(0);
    result |= bindings_presentation_popup_count(0);
    result |= bindings_presentation_popup_key(0, 0);
    result |= bindings_presentation_popup_resource(0, 0, 0);
    result |= bindings_presentation_choice_resource(0, 0, 0);
    result |= action_current(0);
    action_caption(0, 0, 0, 0);
    result |= action_artwork(0, 0);
    result |= bindings_action(0) != FM_ACTION_NONE;
    (void)result;
}
FM_ON(FM_BootSettings, keep_presentation_probes);
