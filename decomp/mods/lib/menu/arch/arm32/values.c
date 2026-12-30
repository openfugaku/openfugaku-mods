/* Per-declaration settings and stock value records; no drawing or stock writes. */
#include "x70_mod_settings_qfn.h"
#include "internal.h"
#include "cards.h"
#include "x70_mod_setting_choices.h"
#include "fm_mod_declarations.h"

/* Unloaded compiler-owned observation scalars. The existing catalog producer
 * exports these through owner_constants; no guest code reads this section. */
const unsigned int FM_MenuItem_native_transaction_offset
FM_WALKTHROUGH_LAYOUT =
    __builtin_offsetof(struct x70_menu_item, native_transaction);
const unsigned int FM_MenuNativeTransaction_size
FM_WALKTHROUGH_LAYOUT =
    sizeof(struct x70_mod_setting_native_transaction);
const unsigned int FM_MenuNativeTransaction_owner_offset
FM_WALKTHROUGH_LAYOUT =
    __builtin_offsetof(struct x70_mod_setting_native_transaction, owner);
const unsigned int FM_MenuNativeTransaction_setting_offset
FM_WALKTHROUGH_LAYOUT =
    __builtin_offsetof(struct x70_mod_setting_native_transaction, setting) +
    __builtin_offsetof(struct x70_mod_setting_stock_id, value);
const unsigned int FM_MenuNativeTransaction_key_limit_offset
FM_WALKTHROUGH_LAYOUT =
    __builtin_offsetof(struct x70_mod_setting_native_transaction, key_limit) +
    __builtin_offsetof(struct x70_mod_setting_stock_key_limit, value);
const unsigned int FM_MenuNativeTransaction_wrapped_stock
FM_WALKTHROUGH_LAYOUT =
    X70_MOD_SETTING_WRAPPED_STOCK;

extern const struct x70_menu_setting_declaration __x70_menu_settings_start[], __x70_menu_settings_end[];
extern struct x70_menu_child __x70_menu_value_children[];
extern struct x70_menu_record __x70_menu_value_records[];
struct value_table { unsigned int children_offset, records_offset, capacity; };
extern const struct value_table __x70_menu_value_tables[];

/* Compiler-produced layout: the builder never guesses C field offsets. */
const unsigned int x70_menu_settings_contract[]
__attribute__((used, aligned(4), section(".x70mod.menu_settings_layout"))) = {
    X70_MENU_SETTINGS_LAYOUT_MAGIC, 2, sizeof(struct x70_menu_setting_declaration), sizeof(struct x70_mod_setting_binding),
    __builtin_offsetof(struct x70_menu_setting_declaration, item),
    __builtin_offsetof(struct x70_menu_setting_declaration, binding),
    __builtin_offsetof(struct x70_menu_setting_declaration, name),
    sizeof(struct x70_menu_child), sizeof(struct x70_menu_record),
    X70_MOD_SETTING_LIMIT - X70_MOD_SETTING_FIRST,
    sizeof(struct x70_menu_item), __builtin_offsetof(struct x70_menu_item, parent),
    __builtin_offsetof(struct x70_menu_item, key), __builtin_offsetof(struct x70_menu_item, parent_item),
};
static unsigned int settings_ready;
/* Only a synchronous BACK from an alias can answer stock's parent selection
 * read. The stored setting, cursor and UI selection cache remain stock-owned. */
static const struct x70_menu_item *return_opener;
static const struct x70_menu_node *return_parent;

/* Stock's BACK probe reads the saved row key for the page it is leaving.
 * On a binding with no_saved_mod_row a mod row's key is not one stock can
 * take, so report no saved value for it; otherwise stock asks for a menu
 * execution and ascends to the tab list instead of closing.
 *
 * The same probe runs when a choice closes back into its list, where stock
 * returns 0x7ffffffe (AF/MF SETTING is absent from ui_translate_setting_value,
 * so ui_menu_rebuild_visible_rows keeps start_8 on the edited row). Only
 * intercept when the cursor already ascended to the parent: on BACK from the
 * list menu_cursor_change_level sets node_0 to the parent before the rebuild
 * probe, while a choice return still has node_0 on the list itself. */
static int saved_mod_row(unsigned int page, int setting)
{
    unsigned int b, i, key = READ(menu_cursor.saved_fd0[page]);
    for (b = 0; b < READ(x70_menu_binding_count); ++b) {
        const struct x70_menu_binding *binding = x70_menu_bindings[b];
        if (!binding->node || !binding->no_saved_mod_row ||
            (unsigned int)binding->node->index_0 != page || binding->node->id_8 != setting ||
            READ(menu_cursor.node_0) == binding->node) continue;
        for (i = 0; i < READ(binding->added); ++i)
            if (binding->items[i] && (unsigned int)binding->items[i]->key == key)
                return 1;
    }
    return 0;
}

int x70_menu_setting_return_value(int phase, unsigned int menu_key, int setting,
                                  unsigned int *value)
{
    if (x70_menu_cards_initial_value(phase,menu_key,setting,value)) return 1;
    if (phase == 0x11 && saved_mod_row(menu_key, setting)) {
        *value = 0;
        return 1;
    }
    if (!return_opener || !return_parent || phase != 0x11 || setting != 0x27 ||
        setting != return_parent->id_8 || menu_key != (unsigned int)return_parent->index_0)
        return 0;
    *value = (unsigned int)return_opener->key;
    return 1;
}
int x70_menu_internal_values_page_return(const struct x70_menu_item *page)
{
    const struct x70_menu_item *previous_opener = return_opener;
    const struct x70_menu_node *previous_parent = return_parent;
    const struct x70_menu_item *opener = x70_menu_page_opener();
    struct x70_menu_node *node = x70_menu_item_node(page);
    struct x70_menu_node *parent = node ? node->parent_14 : 0;
    int result;
    return_opener = 0;
    return_parent = 0;
    if (opener && opener->open_page == page && parent && parent->id_8 == 0x27 &&
        READ(menu_cursor.node_0) == node &&
        (opener->parent ? opener->parent : x70_menu_item_node(opener->parent_item)) == parent) {
        return_opener = opener;
        return_parent = parent;
    }
    result = x70_menu_internal_page_event(page, X70_MENU_CODE(0x11));
    return_opener = previous_opener;
    return_parent = previous_parent;
    return result;
}
static const struct x70_menu_setting_declaration *declaration(const struct x70_menu_item *item)
{
    const struct x70_menu_setting_declaration *entry;
    for (entry=__x70_menu_settings_start; entry<__x70_menu_settings_end; ++entry)
        if (entry->item == item) return entry;
    return 0;
}
static int reserve_settings(void)
{
    const struct x70_menu_setting_declaration *entry;
    struct x70_mod_setting_source source = {0};
    unsigned int count = __x70_menu_settings_end - __x70_menu_settings_start;
    if (settings_ready) return settings_ready == 1;
    if (count + x70_mod_settings_count > X70_MOD_SETTING_LIMIT - X70_MOD_SETTING_FIRST) {
        x70_mod_settings_status |= X70_MOD_SETTING_IDS_EXHAUSTED;
        x70_menu_status |= 16;
        settings_ready = 2;
        return 0;
    }
    for (entry=__x70_menu_settings_start; entry<__x70_menu_settings_end; ++entry) {
        /* Reserve every identity before nodes are built, independent of sort
         * order. The placeholder owns no real parent/row pair. */
        source.context = (void *)entry->item;
        if (x70_mod_setting_build(entry->binding, entry->item,
            X70_MOD_SETTING_LIMIT, X70_MOD_VALUE_NONE, &source)) {
            x70_menu_status |= 16;
            settings_ready = 2;
            return 0;
        }
    }
    settings_ready = 1;
    return 1;
}
unsigned int x70_menu_item_setting(const struct x70_menu_item *item)
{
    const struct x70_menu_setting_declaration *entry;
    if (!item || !reserve_settings()) return 0;
    entry = declaration(item);
    return entry ? entry->binding->setting.id : 0;
}
static const struct value_table *table(const struct x70_menu_item *item)
{
    return &__x70_menu_value_tables[item - __x70_menu_items_start];
}
static struct x70_menu_child *children(const struct x70_menu_item *item)
{
    return (void *)((unsigned char *)__x70_menu_value_children + table(item)->children_offset);
}
static struct x70_menu_record *records(const struct x70_menu_item *item)
{
    return (void *)((unsigned char *)__x70_menu_value_records + table(item)->records_offset);
}
static unsigned int count(void *context)
{
    return x70_menu_internal_choice_count(context);
}
static int current(void *context)
{
    return x70_menu_internal_choice_current(context);
}
unsigned int x70_menu_choice_resource(const struct x70_menu_item *item, unsigned int index)
{
    const struct x70_menu_item *row = item;
    if (!item || index >= x70_menu_choice_capacity(item)) return 0;
    if (item->choice_values) item = item->choice_values;
    /* A row's own caption callback answers for the row: its choices can
     * extend the shared list (a button row adds the buttons it can act as). */
    if (row->choice_resource_fn || item->choice_resource_fn) {
        unsigned int resource = row->choice_resource_fn ? row->choice_resource_fn(row, index)
                                                        : item->choice_resource_fn(item, index);
        if (resource) return resource;
    }
    return x70_menu_internal_text_resource(item, index, X70_MENU_TEXT_ICON_NONE, x70_menu_choice_bitmap(item, index) ? CHOICE_ICON_INDENT : 0);
}
static unsigned int choice_resource(void *context, unsigned int index)
{
    return x70_menu_choice_resource(context, index);
}
static int allowed(void *context, unsigned int index)
{
    return x70_menu_internal_choice_allowed(context, index);
}
static void staged_changed(void *context, int index)
{
    const struct x70_menu_item *item = context;
    FM_LOG(Choice_Preview,item,index,0);
    FM_LOG_VOID(item, item->staged_changed, Callback_Preview, index, 1, item->staged_changed(item, index));
}
static void staged_discarded(void *context, int previous)
{
    const struct x70_menu_item *item = context;
    FM_LOG(Choice_Discard,item,previous,0);
    FM_LOG_VOID(item, item->staged_discarded, Callback_Discard, previous, 1, item->staged_discarded(item, previous));
}
static int heading(void *context)
{
    const struct x70_menu_item *item=context;
    return item->heading || (item->disabled && item->disabled(item));
}
int x70_menu_item_shown_by_feature(const struct x70_menu_item *item)
{
    if (FM_Menu_anyFeatureHidden()) {
        const struct x70_menu_setting_declaration *entry = declaration(item);
        if (entry && entry->feature && fm_feature_hidden(entry->feature)) return 0;
    }
    return 1;
}
int x70_menu_item_shown(const struct x70_menu_item *item)
{
    if (!x70_menu_item_shown_by_feature(item)) return 0;
    return !item->visible || FM_LOG_CALL(item, item->visible, Callback_Query, 0, 0, item->visible(item));
}
static int visible(void *context)
{
    return x70_menu_item_shown(context);
}
static unsigned int value_resource(void *context)
{
    const struct x70_menu_item *item = context;
    return FM_LOG_CALL(item, item->value_resource_fn, Callback_Query, 0, 0, item->value_resource_fn(item));
}
static const char *value_text(void *context)
{
    const struct x70_menu_item *item = context;
    return FM_LOG_CALL(item, item->value_text, Callback_Query, 0, 0, item->value_text(item));
}
static int card_row(const struct x70_menu_item *item)
{
    int index = x70_menu_internal_item_index(item);
    return (item->parent_item && item->parent_item->page) ||
        (index >= 0 && x70_menu_item_binding[index] && x70_menu_item_binding[index]->plain_rows);
}
/* Invoked by the existing current-value dispatch, on the UI thread. Refresh
 * only resource words: popup keys/order and the committed owner are untouched. */
/* Settings generation + 1 at each item's last full refresh (0: never). The
 * refresh is also the binding source's refresh, so it runs on every
 * current-value read (lib/resources settings.c source_current), including
 * reads stock makes inside its own commit, deep on the UI task. Choice
 * resources change only when a stock setting is applied (availability) or
 * the item's own value changes; apply() covers the latter. On the X100T 1.11
 * (3 KB UI stack, channel 1 at 0xda5f00) a full refresh there for D RANGE
 * PRIORITY went past the stack's end and the stock task watchdog
 * (0x009411f0) halted the camera. */
X70_SHARED static unsigned int refreshed_generation[MAX_ITEMS];
/* Word 0 of a choice record is the row value the list draws. Where a binding's
 * rows take a stock picker's page (RAW CONVERSION), they show a value only if
 * that picker's records carry one: stock RAW CONVERSION's are 0, so no value
 * column, and a value drawn there wraps past the OSD's right edge. */
static int row_value_shown(const struct x70_menu_item *item)
{
    int index = x70_menu_internal_item_index(item);
    const struct x70_menu_node *template = index >= 0 && x70_menu_item_binding[index] ?
        x70_menu_item_binding[index]->choice_template : 0;
    return !template || !template->records_1c || template->records_1c[0].word[0];
}
static void refresh_record(const struct x70_menu_item *item, unsigned int i)
{
    const struct x70_menu_setting_declaration *entry = declaration(item);
    records(item)[i].word[0] = row_value_shown(item) ?
        x70_mod_setting_value_resource(entry->binding->setting.id, children(item)[i].key) : 0;
}
static void refresh_resources(void *context)
{
    const struct x70_menu_item *item = context;
    const struct x70_menu_setting_declaration *entry = declaration(item);
    struct x70_menu_record *record = records(item);
    struct x70_menu_child *child = children(item);
    int index = x70_menu_internal_item_index(item);
    unsigned int i, generation = x70_settings_generation() + 1u;
    /* An alias opener owns no value records (mod_menu_settings.plan), and
     * x70_menu_internal_values_build never points its node at any. */
    if (item->page || item->event || item->open_page || card_row(item)) return;
    if (index >= 0 && READ(refreshed_generation[index]) == generation) return;
    if (!x70_menu_internal_has_choices(item)) {
        record[0].word[0] = row_value_shown(item) ? x70_mod_setting_value_resource(entry->binding->setting.id, 0) : 0;
    } else {
        for (i=0; i+1<table(item)->capacity && child[i].key != X70_MENU_CHILD_END_KEY; ++i)
            refresh_record(item, i);
    }
    if (index >= 0) WRITE(refreshed_generation[index], generation);
}
static void apply(void *context, unsigned int index)
{
    const struct x70_menu_item *item = context;
    FM_LOG(Choice_Commit,item,index,0);
    if (item->dynamic_choices) {
        FM_LOG_VOID(item, item->dynamic_choices->apply, Callback_Apply, index, 1, item->dynamic_choices->apply(item, index));
        if (item->dynamic_choices->commit) item->dynamic_choices->commit(item, index);
    } else {
        WRITE(*item->value, item->choices[index].value);
        if (item->changed) FM_LOG_VOID(item, item->changed, Callback_Changed, index, 1, item->changed(item->choices[index].value));
        if (item->file) FM_NativeSettingsRequestSave(item->file, 0);
    }
    /* No refresh here. A record holds one key's value resource, which does not
     * depend on which key is current; a stock setting application advances the
     * generation, and opening the popup rebuilds the records. Even one record's
     * refresh inside the commit (projection, then the owner's availability, then
     * stock ui_setting_availability) went past the X100T UI stack's end. */
}
unsigned int x70_menu_item_value_resource(const struct x70_menu_item *item)
{
    unsigned int id = x70_menu_item_setting(item);
    return id ? x70_mod_setting_value_resource(id, x70_mod_setting_current(id)) : 0;
}
int x70_menu_choice_index(const struct x70_menu_item *item)
{
    struct x70_menu_node *node = x70_menu_item_node(item);
    unsigned int raw = READ(menu_cursor.start_8), key;
    if (!node || READ(menu_cursor.node_0) != node || !READ(menu_cursor.active_1368) ||
        raw >= table(item)->capacity-1) return -1;
    key = node->children_18[raw].key;
    return key < x70_menu_choice_capacity(item) ? (int)key : -1;
}
int x70_menu_internal_values_build(const struct x70_menu_item *item, struct x70_menu_node *node)
{
    const struct x70_menu_setting_declaration *entry;
    struct x70_menu_node *parent;
    struct x70_mod_setting_source source = {0};
    if (!x70_menu_item_setting(item)) return 0;
    entry = declaration(item);
    source.context = (void *)item;
    source.visible = visible;
    source.disabled = item->heading || item->disabled ? heading : 0;
    source.refresh = refresh_resources;
    if (x70_menu_internal_has_choices(item) && x70_menu_choice_capacity(item)) {
        source.choice_capacity = x70_menu_choice_capacity(item);
        source.choice_count = count;
        source.choice_current = current;
        source.choice_resource = choice_resource;
        source.choice_allowed = allowed;
        if (item->dynamic_choices ? !!item->dynamic_choices->apply : !!item->value)
            source.choice_apply = apply;
        source.staged_changed = item->staged_changed ? staged_changed : 0;
        source.staged_discarded = item->staged_discarded ? staged_discarded : 0;
    }
    source.value_resource = item->value_resource;
    source.value_resource_fn = item->value_resource_fn ? value_resource : 0;
    source.value_text = item->value_text ? value_text : 0;
    source.value_label = item->value_label;
    source.native_transaction = item->native_transaction;
    parent = item->parent ? item->parent : item->parent_item ? x70_menu_item_node(item->parent_item) : 0;
    if (x70_mod_setting_build(entry->binding, item,
        parent ? (unsigned int)parent->id_8 : X70_MOD_SETTING_LIMIT,
        parent ? (unsigned int)item->key : X70_MOD_VALUE_NONE, &source)) {
        x70_menu_status |= 16;
        return 0;
    }
    if (item->page || item->event || item->open_page) return 1;
    node->children_18 = children(item);
    node->records_1c = records(item);
    return x70_menu_internal_values_refresh(item);
}
/* A replacement hidden by its feature gives its parent row key back: the
 * stock row's own availability answers for that row while it is hidden. */
void x70_menu_internal_values_row(const struct x70_menu_item *item, int shown)
{
    const struct x70_menu_setting_declaration *entry;
    if (!x70_menu_item_setting(item) || !item->parent) return;
    entry = declaration(item);
    if (x70_mod_setting_build(entry->binding, item, (unsigned int)item->parent->id_8,
        shown ? (unsigned int)item->key : X70_MOD_VALUE_NONE, &entry->binding->source))
        x70_menu_status |= 16;
}
int x70_menu_internal_values_refresh(const struct x70_menu_item *item)
{
    unsigned int id = x70_menu_item_setting(item);
    int result = x70_mod_setting_choices(id, (x70_qfn_child *)children(item),
        (x70_qfn_record *)records(item), table(item)->capacity, card_row(item));
    if (result < 0) { x70_menu_status |= 16; return 0; }
    /* Rebuilt children may hold other keys: the next read refreshes them all. */
    {
        int index = x70_menu_internal_item_index(item);
        if (index >= 0) WRITE(refreshed_generation[index], 0);
    }
    /* A display-only value has a record for the stock value lookup's fallback,
     * but no selectable children and no popup activation. */
    if (!x70_menu_internal_has_choices(item)) {
        children(item)[0].key = X70_MENU_CHILD_END_KEY;
        children(item)[0].node = 0;
    }
    return 1;
}

int x70_menu_refresh_choices(const struct x70_menu_item *item)
{
    return item && x70_menu_internal_has_choices(item) && x70_menu_internal_values_refresh(item);
}

int x70_menu_build_choice_popup(const struct x70_menu_item *item, struct x70_menu_node *node)
{
    if (!item || !node || item->parent || item->parent_item || item->page ||
        item->event || item->open_page || !x70_menu_internal_has_choices(item)) return -1;
    *node = (struct x70_menu_node){.id_8=x70_menu_item_setting(item), .value_c=7};
    return node->id_8 && x70_menu_internal_values_build(item, node) ? 0 : -1;
}
