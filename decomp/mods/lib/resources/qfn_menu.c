/* Declaration-owned Q/Fn adapters; stock draws existing native choice data. */
#include "api.h"
#ifndef XPP_TARGET
#include "fm_action.h"
#endif
#include "x70_qfn_menu.h"
#include "fm_log.h"
#include "qfn_native_target.h"
extern struct x70_menu_node *menu_tree_roots[];

static unsigned int logical_count(const struct x70_menu_item *item)
{
    unsigned int count = x70_menu_choice_capacity(item);
    return item->dynamic_choices ? FM_LOG_CALL(item, item->dynamic_choices->count, Callback_Query, 0, 0, item->dynamic_choices->count(item)) : count;
}
static void refresh(struct x70_qfn_menu_binding *adapter)
{
    unsigned int i,j,rows,count=logical_count(adapter->item);
    unsigned int capacity=x70_menu_choice_capacity(adapter->item);
    struct x70_menu_node *popup=x70_menu_item_node(adapter->item);
    int standalone=!popup && adapter->standalone_popup.id_8;
    struct x70_menu_record *records=adapter->q_choices.records_1c;
    struct x70_menu_qtile_value value;
    /* A stock action without a menu row (composite DRIVE) owns its popup.
     * Its Q records change only with its count: fill them once per count.
     * current()/count() run on every Q/Fn query, and rebuilding the choices
     * there kept UILIB busy for seconds after an Fn value commit. */
    if (standalone) {
        if (adapter->standalone_filled==count+1) return;
        popup=&adapter->standalone_popup;
    }
    if (!adapter->item->dynamic_choices || !records || !popup || count>capacity) return;
    for (rows=0;rows<=capacity+1 && popup->children_18[rows].key!=X70_MENU_CHILD_END_KEY;++rows) {}
    /* Labels resolve dynamically through permanent per-index resources. Only
     * rebuild keys when the count changes: Fn owns prepared words 5/6 while
     * drawing, and a count/current query must not erase those captions. */
    if (rows!=count+1 && !x70_menu_refresh_choices(adapter->item)) return;
    for (i=0;i<=count;++i) {
        value.primary=value.secondary=0;
        if (i) x70_menu_qtile_value(adapter->item,i-1,&value);
        records[i].word[0]=value.primary;records[i].word[1]=value.secondary;
        for (j=2;j<8;++j) records[i].word[j]=0;
    }
    if (standalone) adapter->standalone_filled=count+1;
}
static unsigned int current(void *context)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    unsigned int i, count = logical_count(item);
    int index;
    refresh(context);
    if (item->dynamic_choices) {
        index = item->dynamic_choices->current ? FM_LOG_CALL(item, item->dynamic_choices->current, Callback_Query, 0, 0, item->dynamic_choices->current(item)) : -1;
        return index >= 0 && (unsigned int)index < count ? (unsigned int)index : X70_MOD_VALUE_NONE;
    }
    for (i = 0; i < count; ++i)
        if (item->choices[i].value == *item->value) return i;
    return X70_MOD_VALUE_NONE;
}
static unsigned int count(void *context)
{
    /* Name/key lookups also count choices while ordinary menus draw. The
     * picker entry's current() query refreshes its artwork; a count must not
     * rebuild that artwork for every value read. */
    return logical_count(((struct x70_qfn_menu_binding *)context)->item) + 1;
}
static unsigned int key(void *context, unsigned int index)
{ (void)context; return index ? index - 1 : X70_MOD_VALUE_BLANK; }
static unsigned int resource(void *context, unsigned int index)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    struct x70_menu_qtile_value value = {0,0};
    if (index && !item->q_assignable) return x70_menu_choice_resource(item, index - 1);
    if (index) x70_menu_qtile_value(item, index - 1, &value);
    return value.primary;
}
static unsigned int extra_resource(void *context, unsigned int index)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    struct x70_menu_qtile_value value = {0,0};
    if (index) x70_menu_qtile_value(item, index - 1, &value);
    return value.secondary;
}
static int status(void *context)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    return x70_menu_item_shown(item) ? 0 : 2;
}
static int allowed(void *context, unsigned int value)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    if (value >= logical_count(item)) return 3;
    return item->dynamic_choices && item->dynamic_choices->allowed &&
        !FM_LOG_CALL(item, item->dynamic_choices->allowed, Callback_Query, 0, 0, item->dynamic_choices->allowed(item, value)) ? 2 : 0;
}
static void apply(void *context, unsigned int value)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    if (allowed(context, value)) return;
    FM_LOG(Choice_Commit,item,value,0);
    if (item->dynamic_choices) FM_LOG_VOID(item, item->dynamic_choices->apply, Callback_Apply, value, 1, item->dynamic_choices->apply(item, value));
    else {
        *item->value = item->choices[value].value;
        if (item->changed) FM_LOG_VOID(item, item->changed, Callback_Changed, value, 1, item->changed(*item->value));
        if (item->file) FM_NativeSettingsRequestSave(item->file, 0);
    }
}
static void preview(void *context, unsigned int value)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    FM_LOG(Choice_Preview,item,value,0);
    if (item->staged_changed) FM_LOG_VOID(item, item->staged_changed, Callback_Preview, (int)value, 1, item->staged_changed(item, (int)value));
}
static void restore(void *context, unsigned int value)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    FM_LOG(Choice_Discard,item,value,0);
    if (item->staged_discarded)
        FM_LOG_VOID(item, item->staged_discarded, Callback_Discard, value == X70_MOD_VALUE_NONE ? -1 : (int)value, 1, item->staged_discarded(item, value == X70_MOD_VALUE_NONE ? -1 : (int)value));
}
static unsigned int column_resource(void *context, unsigned int value)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    return FM_LOG_CALL(item, item->fn_column_resource, Callback_Query, 0, 0, item->fn_column_resource(item, value));
}
static const char *value_name(void *context, unsigned int key)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    if (key >= logical_count(item)) return 0;
    if (item->choice_name) return item->choice_name(item,key);
    if (item->option_names) return item->option_names[key];
    return item->choices ? item->choices[key].name : 0;
}
static void fn_action(void *context)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    FM_LOG_VOID(item, item->fn_action, Callback_Fn, 0, 1, item->fn_action(item));
}
#ifndef XPP_TARGET
static const char *assignment_text(const struct x70_text_resource *resource)
{
    const struct x70_menu_item *item = ((const struct x70_qfn_menu_binding *)
        ((const char *)resource - __builtin_offsetof(struct x70_qfn_menu_binding, assignment)))->item;
    return item->label_text ? item->label_text(item) : item->label;
}
#endif
static void trigger_phase(void *context, enum x70_trigger_phase phase, unsigned int key)
{
    const struct x70_menu_item *item = ((struct x70_qfn_menu_binding *)context)->item;
    item->trigger_phase(item, phase, key);
}
static int icon_is_glyph(unsigned int icon)
{ return icon >= 0xe000u && icon <= 0xf8ffu; }
int x70_qfn_menu_register(struct x70_qfn_menu_binding *adapter,
    const struct x70_menu_item *item, x70_action_t action, unsigned int tile, unsigned int label,
    x70_qfn_record *q_records, unsigned int records_capacity, unsigned int assignments)
{
    const struct x70_menu_node *node = 0;
    unsigned int capacity = 0, i, icon;
    int choices;
    if (!adapter || !item || !label || adapter->item || assignments & ~X70_QFN_ASSIGN_BOTH ||
        ((assignments & X70_QFN_ASSIGN_Q) && !item->q_assignable) ||
        (item->parent_item && item->parent_item->page && !item->q_context_free)) return -1;
    if (!x70_menu_item_setting(item)) return -1;
    choices = item->dynamic_choices || item->choices;
    if (choices) {
        if (!q_records || item->page || item->event || item->open_page ||
            (item->dynamic_choices ? !item->dynamic_choices->apply : !item->value)) return -1;
        node = x70_menu_item_node(item);
        if (!node && !item->parent && !item->parent_item &&
            !x70_menu_build_choice_popup(item, &adapter->standalone_popup))
            node = &adapter->standalone_popup;
        capacity = x70_menu_choice_capacity(item);
        if (!node || !capacity || logical_count(item) > capacity || records_capacity < capacity + 1) return -1;
        for (i=0;(assignments & X70_QFN_ASSIGN_Q) && i<logical_count(item);++i) {
            struct x70_menu_qtile_value value;
            x70_menu_qtile_value(item, i, &value);
            if (!value.primary) return -1;
        }
    } else if (!item->fn_action || q_records || records_capacity || tile != X70_QFN_NO_TILE) return -1;
    adapter->item = item;
    adapter->committed = (struct x70_mod_setting) {
        .context = adapter, .current = current, .count = count, .key = key,
        .resource = resource, .row_status = status, .value_status = allowed, .apply = apply
    };
    if (choices) {
        adapter->q_choices = *node;
        adapter->q_choices.index_0 = QFN_NATIVE_Q_SCENE;
        adapter->q_choices.value_4 = 11; /* native Q, not an ordinary STD popup */
        adapter->q_choices.parent_14 = menu_tree_roots[QFN_NATIVE_Q_SCENE];
        adapter->q_choices.records_1c = (struct x70_menu_record *)q_records;
    }
    icon = x70_menu_item_bitmap(item);
    adapter->binding = (struct x70_qfn_binding) {
        .owner = item, .name = x70_action_name(action), .setting = &adapter->committed,
        .tile = tile, .label = label, .choices = choices ? (const x70_qfn_node *)&adapter->q_choices : 0,
        .popup = (const x70_qfn_node *)node, .preview = choices ? preview : 0, .restore = choices ? restore : 0,
        .fn_column_resource = item->fn_column_resource ? column_resource : 0,
        .fn_action = item->fn_action ? fn_action : 0,
        /* A native record names a bitmap or a stock caption. An icon font glyph
         * is neither: only the row label below carries it. */
        .menu_icon = icon_is_glyph(icon) ? 0 : icon,
        .assignment_label = x70_menu_artwork_caption(item,X70_MENU_ICON),
        .q_title_resource = x70_menu_artwork_caption(item,X70_QTILE_ICON),
        .short_label = item->short_label,
        .value_name = choices ? value_name : 0,
        .q_value_extra = choices ? extra_resource : 0,
        .trigger_phase = item->trigger_phase ? trigger_phase : 0,
        .trigger_hold = item->trigger_hold,
        .assignments = assignments
    };
#ifndef XPP_TARGET
    /* The Fn and Q assignment lists draw stock rows as one string, icon glyph
     * then name. Without an artwork caption, list this item the same way: a
     * row label with its menu icon, not the plain label, which takes the
     * value-popup inset and puts any icon over the name. */
    if (!adapter->binding.assignment_label) {
        adapter->assignment = (struct x70_text_resource){.magic = X70_TEXT_RESOURCE_MAGIC,
            .text_fn = assignment_text, .icon = icon, .row_label = X70_TEXT_ROW_LIST};
        adapter->binding.assignment_label = X70_RESOURCE_ID(adapter->assignment);
    }
#endif
    /* A legacy native presenter can serve an existing declared action without
     * introducing a second registry action under the same saved name. */
    unsigned int declared = item->tree_node != 0;
#ifndef XPP_TARGET
    FM_ActionId action_id = FM_Action_find(adapter->binding.name);
    if (action_id != FM_ACTION_NONE && FM_Id_number(action_id) >= FM_ID_MOD_FIRST &&
        FM_Id_number(action_id) <= FM_ID_MOD_LAST) declared = 1;
#endif
    if ((declared ? x70_qfn_register_declared : x70_qfn_register)(&adapter->binding)) {
        adapter->item = 0;
        return -1;
    }
    return choices && x70_qfn_choice_records(x70_menu_item_setting(item), q_records, records_capacity) < 0 ? -1 : 0;
}
