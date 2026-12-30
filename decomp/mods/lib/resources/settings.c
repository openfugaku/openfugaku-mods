/* X70 1.10 mod settings; namespace and hook proof in README.md. */
#include "x70_mod_settings_qfn.h"
#include "api.h"
#include "x70mod.h"
#include "x70_mod_setting_choices.h"
#include "x70_settings_preview.h"
#include "stock_choice_internal.h"
#include "x70_stock_choices.h"
#include "fm_settings_gates.h"
#include <string.h>
#if X70_MENU_NODE_BYTES == 0x24
#include "ui/core/ui_core_frame_state.h"
#endif

/* Passive host inspection only; this section is never loaded into guest RAM. */
#ifdef __ELF__
const unsigned int x70_walkthrough_binding_layout[]
__attribute__((used, aligned(4), section(".x70mod.walkthrough_binding_layout"))) = {
    0x78575442u, 1, sizeof(struct x70_mod_setting_binding),
    __builtin_offsetof(struct x70_mod_setting_binding, setting.apply),
    __builtin_offsetof(struct x70_mod_setting_binding, source.choice_capacity)
};
#endif

extern int x70_settings_availability_stock(unsigned int id, unsigned int key);
/* Optional Q/Fn backend retains the raw descriptor. Dispatch here, never in
 * that descriptor's callbacks, to avoid recursion through its preview path. */
extern int x70_qfn_current(unsigned int id, unsigned int *key) __attribute__((weak));
extern int x70_qfn_apply(unsigned int id, unsigned int key) __attribute__((weak));
extern int x70_qfn_catalog_availability(unsigned int parent, unsigned int key, int *status) __attribute__((weak));
static X70_SHARED struct x70_mod_setting_state *registered;
/* IDs occupy a fixed namespace. Row queries use a half-full hash table so
 * stock availability never walks every registered mod on each recursive call.
 * Registration is permanent; the list remains the owner/enumeration view. */
#define SETTING_COUNT (X70_MOD_SETTING_LIMIT - X70_MOD_SETTING_FIRST)
#define ROW_SLOTS (2 * SETTING_COUNT)
static X70_SHARED struct x70_mod_setting_state *by_id[SETTING_COUNT];
static X70_SHARED struct x70_mod_setting_state *by_row[ROW_SLOTS];
static unsigned int row_slot(unsigned int parent, unsigned int key)
{
    unsigned int slot = (parent * 31u + key) & (ROW_SLOTS - 1);
    while (by_row[slot] &&
           (by_row[slot]->setting->parent_setting != parent || by_row[slot]->setting->row_key != key))
        slot = (slot + 1) & (ROW_SLOTS - 1);
    return slot;
}
/* Registrations are permanent. Every lower automatic ID remains occupied,
 * so later allocations need not rescan that prefix for every candidate. */
static X70_SHARED unsigned int next_automatic_id = X70_MOD_SETTING_FIRST;
X70_SHARED unsigned int x70_mod_settings_status, x70_mod_settings_count;
static int reject(unsigned int status)
{
    x70_mod_settings_status |= status;
    return -1;
}
static int native_transaction_valid(const struct x70_mod_setting_native_transaction *transaction)
{
    switch (transaction->owner) {
    case X70_MOD_SETTING_MOD_RAM:
        return transaction->setting.value == 0 && transaction->key_limit.value == 0;
    case X70_MOD_SETTING_WRAPPED_STOCK:
        return transaction->setting.value < X70_MOD_SETTING_FIRST && transaction->key_limit.value == 0;
    case X70_MOD_SETTING_STAGED_STOCK:
        return transaction->setting.value < X70_MOD_SETTING_FIRST && transaction->key_limit.value != 0;
    default:
        return 0;
    }
}
static struct x70_mod_setting_state *find(unsigned int id)
{
    if (id < X70_MOD_SETTING_FIRST || id >= X70_MOD_SETTING_LIMIT) return 0;
    return by_id[id - X70_MOD_SETTING_FIRST];
}
/* A target gate can delegate unregistered IDs to its stock implementation. */
int x70_mod_setting_is_registered(unsigned int id)
{
    return find(id) != 0;
}
/* Settings gates route the whole reserved window (x70_mod_setting_ids.h) to
 * mod code. An id past the allocator limit is never handed out, so one that
 * arrives is refused with the unregistered answer and recorded: never passed
 * to stock, whose tables it would index out of range. */
X70_SHARED unsigned int x70_mod_setting_refusals, x70_mod_setting_refused_id;
static int refused(unsigned int id)
{
    if (id < X70_MOD_SETTING_LIMIT ||
        id - X70_MOD_SETTING_ID_FIRST >= X70_MOD_SETTING_ID_RESERVED_SPAN) return 0;
    ++x70_mod_setting_refusals;
    x70_mod_setting_refused_id = id;
    return 1;
}
int x70_mod_setting_gate_owns(unsigned int id)
{
    return !refused(id) && find(id) != 0;
}
int x70_mod_setting_owns_row(unsigned int id, unsigned int parent, unsigned int key)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    return setting && setting->parent_setting == parent && setting->row_key == key;
}
unsigned int x70_mod_setting_id_for_owner(const void *owner)
{
    struct x70_mod_setting_state *state;
    for (state = registered; state; state = state->next)
        if (state->owner == owner) return state->id;
    return 0;
}
int (x70_mod_setting_register)(const struct x70_mod_setting *setting,
                              struct x70_mod_setting_state *state, const void *owner)
{
    unsigned int id;
    if (!setting || !state || !owner || !setting->current || !setting->count ||
        !setting->key || !setting->resource || !native_transaction_valid(&setting->native_transaction))
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    if (state->setting) return reject(X70_MOD_SETTING_STORAGE_IN_USE);
    if (x70_mod_setting_id_for_owner(owner)) return reject(X70_MOD_SETTING_DUPLICATE);
    id = setting->id;
    if (!id) {
        for (id = next_automatic_id; id < X70_MOD_SETTING_LIMIT && find(id); ++id) {}
        if (id == X70_MOD_SETTING_LIMIT) return reject(X70_MOD_SETTING_IDS_EXHAUSTED);
        next_automatic_id = id + 1;
    } else if (id < X70_MOD_SETTING_FIRST || id >= X70_MOD_SETTING_LIMIT) {
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    }
    if (find(id)) return reject(X70_MOD_SETTING_DUPLICATE);
    state->setting = setting;
    state->owner = owner;
    state->id = id;
    state->staged = state->previewing = 0;
    state->next = registered;
    registered = state;
    by_id[id - X70_MOD_SETTING_FIRST] = state;
    by_row[row_slot(setting->parent_setting, setting->row_key)] = state;
    ++x70_mod_settings_count;
    return 0;
}
/* A layout asks the same (id, key) dozens of times per built row, mostly
 * through stock's recursive eligibility. Epoch 0 is never valid. */
#define AVAILABILITY_SLOTS 64u
static X70_SHARED struct { unsigned int id, key, epoch; int status; } availability_cache[AVAILABILITY_SLOTS];
static X70_SHARED unsigned int availability_epoch, availability_open;
void x70_mod_setting_availability_scope(int open)
{
    if (open && !++availability_epoch) ++availability_epoch;
    availability_open = open != 0;
}
/* A query that makes constraints answer differently (D RANGE PRIORITY's own
 * eligibility query) must neither read nor fill the layout cache. */
static X70_SHARED unsigned int availability_uncached;
void x70_mod_setting_availability_uncached(int enter)
{
    if (enter) ++availability_uncached;
    else if (availability_uncached) --availability_uncached;
}
static void availability_changed(void)
{
    if (!++availability_epoch) ++availability_epoch;
}
/* Stock settings with mod choices appended (settings_hooks.S gates). */
X70_SHARED unsigned int x70_stock_override_ids[X70_STOCK_CHOICE_CAPACITY];
X70_SHARED const struct x70_persistent_stock_choice *x70_stock_choices[X70_STOCK_CHOICE_CAPACITY];
/* 1: ordinary native picker, 2: selected native Q tile. The framework keeps
 * external state and committed SD values outside native preview images. */
X70_SHARED static unsigned int stock_preview[X70_STOCK_CHOICE_CAPACITY], stock_previous[X70_STOCK_CHOICE_CAPACITY];
/* Bit (id & 31) of every enrolled id: most lookups are for ids nobody enrolled. */
X70_SHARED static unsigned int stock_override_bits;
extern unsigned int x70_settings_current_stock(unsigned int id);
extern void x70_settings_apply_stock(unsigned int id, unsigned int key);
extern void x70_settings_profile_stock(unsigned int id, unsigned int key, int image);
extern unsigned int x70_settings_lookup_stock(int mode, unsigned int id, unsigned int key);

int x70_stock_choice_enroll(const struct x70_persistent_stock_choice *override)
{
    unsigned int i, j;
    if (!override || !override->setting || override->setting >= X70_MOD_SETTING_FIRST ||
        !override->key_count || !override->settings_key || !override->settings_key[0] ||
        strlen(override->settings_key) > X70_STOCK_CHOICE_SETTING_MAX || !override->value_names ||
        override->first_key + override->key_count < override->first_key || !override->current || !override->apply || !override->clear ||
        !fm_settings_choice_attachable(override->setting))
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    for (i = 0; i < override->key_count; ++i) {
        const char *name = override->value_names[i];
        if (!name || !name[0] || strlen(name) > X70_STOCK_CHOICE_VALUE_MAX) return reject(X70_MOD_SETTING_BAD_DECLARATION);
        for (j = 0; j < i; ++j)
            if (!strcmp(name, override->value_names[j])) return reject(X70_MOD_SETTING_DUPLICATE);
    }
    for (i = 0; i < X70_STOCK_CHOICE_CAPACITY; ++i)
        if (x70_stock_choices[i] && (x70_stock_override_ids[i] == override->setting ||
            !strcmp(x70_stock_choices[i]->settings_key, override->settings_key)))
            return reject(X70_MOD_SETTING_DUPLICATE);
    for (i = 0; i < X70_STOCK_CHOICE_CAPACITY; ++i)
        if (!x70_stock_override_ids[i]) {
            x70_stock_choices[i] = override;
            x70_stock_override_ids[i] = override->setting;
            stock_override_bits |= 1u << (override->setting & 31u);
            return 0;
        }
    return reject(X70_MOD_SETTING_BAD_DECLARATION);
}

static const struct x70_persistent_stock_choice *stock_override(unsigned int id)
{
    unsigned int i;
    if (!id || !(stock_override_bits >> (id & 31u) & 1u)) return 0;
    /* Enrollments append into the first free slot and are never removed. */
    for (i = 0; i < X70_STOCK_CHOICE_CAPACITY; ++i) {
        unsigned int registered = x70_stock_override_ids[i];
        if (!registered) break;
        if (registered == id) return x70_stock_choices[i];
    }
    return 0;
}

/* Optional providers the C gates and the shared preview ask through the
 * dispatcher: lib/menu's parent-return value and the stock live preview. */
extern int x70_menu_setting_return_value(int phase, unsigned int menu_key, int setting,
                                         unsigned int *value) __attribute__((weak));
extern int FM_StockAction_livePreviewContext(unsigned int id) __attribute__((weak));

int fm_settings_return_value(int phase, unsigned int menu_key, int setting, unsigned int *value)
{
    return x70_menu_setting_return_value && x70_menu_setting_return_value(phase, menu_key, setting, value);
}

int fm_settings_live_preview_context(unsigned int id)
{
    return FM_StockAction_livePreviewContext && FM_StockAction_livePreviewContext(id);
}

enum fm_settings_route fm_settings_gate_routes(unsigned int id)
{
    if (id - X70_MOD_SETTING_ID_FIRST < X70_MOD_SETTING_ID_RESERVED_SPAN) return FM_SETTINGS_ROUTE_MOD;
    return stock_override(id) ? FM_SETTINGS_ROUTE_CHOICE : FM_SETTINGS_ROUTE_STOCK;
}

int x70_stock_choice_previewing(unsigned int id)
{
    unsigned int i;
    for (i = 0; i < X70_STOCK_CHOICE_CAPACITY; ++i)
        if (x70_stock_override_ids[i] == id) return stock_preview[i] != 0;
    return 0;
}

static int mod_key(const struct x70_persistent_stock_choice *override, unsigned int key)
{
    return override && key - override->first_key < override->key_count;
}

int x70_stock_choice_is_extension(unsigned int setting, unsigned int key)
{
    return mod_key(stock_override(setting), key);
}

unsigned int x70_stock_choice_artwork(unsigned int setting, unsigned int key)
{
    const struct x70_persistent_stock_choice *override = stock_override(setting);
    return mod_key(override, key) && override->artwork ?
        override->artwork(override->context, key) : 0;
}

unsigned int x70_stock_choice_artwork_height(unsigned int setting, unsigned int key)
{
    const struct x70_persistent_stock_choice *override = stock_override(setting);
    return mod_key(override, key) ? override->artwork_height : 0;
}

unsigned int x70_stock_choice_remembered(const struct x70_persistent_stock_choice *choice)
{
    return (choice->remembered ? choice->remembered : choice->current)(choice->context);
}

unsigned int x70_stock_choice_selected(unsigned int id)
{
    const struct x70_persistent_stock_choice *override = stock_override(id);
    unsigned int key = override ? override->current(override->context) : X70_MOD_VALUE_NONE;
    return mod_key(override, key) ? key : X70_MOD_VALUE_NONE;
}
FM_CORE1_CODE(x70_stock_choice_selected);  /* x70_stock_override_current's choice lookup */
/* Its one pointer call is an enrolled choice's current(); every choice is an
 * X70_STOCK_CHOICE, which records {&choice, sizeof} in .x70mod.stock_choices. */
FM_CORE1_DISPATCH_FIELD(x70_stock_choice_selected, ".x70mod.stock_choices", 8,
                        struct x70_persistent_stock_choice, current);

unsigned int x70_stock_override_current(unsigned int id)
{
    unsigned int key = x70_stock_choice_selected(id);
    return key != X70_MOD_VALUE_NONE ? key : x70_settings_current_stock(id);
}
FM_CORE1_CODE(x70_stock_override_current);  /* the current-setting gate's mod path: stock code on core 1 asks too */

static void stock_preview_begin(unsigned int id)
{
    unsigned int i, context;
    context = x70_settings_preview_context(id);
    if (!context) return;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i) {
        const struct x70_persistent_stock_choice *owner = x70_stock_choices[i];
        if (x70_stock_override_ids[i] == id && owner && !stock_preview[i]) {
            stock_preview[i] = context;
            unsigned int key = x70_stock_choice_remembered(owner);
            stock_previous[i] = mod_key(owner, key) ? key : x70_settings_current_stock(id);
            return;
        }
    }
}

void x70_stock_override_apply(unsigned int id, unsigned int key)
{
    const struct x70_persistent_stock_choice *override = stock_override(id);
    stock_preview_begin(id);
    availability_changed();
    if (mod_key(override, key)) {
        override->apply(override->context, key);
        x70_stock_choice_changed(id);
        return;
    }
    if (override) override->clear(override->context, key);
    x70_settings_apply_stock(id, key);
    if (override) x70_stock_choice_changed(id);
}

unsigned int x70_stock_choice_profile_value(unsigned int id)
{
    const struct x70_persistent_stock_choice *owner=stock_override(id);
    unsigned int key=owner ? x70_stock_choice_remembered(owner) : X70_MOD_VALUE_NONE;
    if (!mod_key(owner,key)) return X70_MOD_VALUE_NONE;
    return owner->profile_value ? owner->profile_value(owner->context,key) : key;
}

static int mod_profile_value(const struct x70_persistent_stock_choice *owner,unsigned int value)
{
    unsigned int i;
    if (!owner || !owner->profile_value) return mod_key(owner,value);
    for (i=0;i<owner->key_count;++i)
        if (owner->profile_value(owner->context,owner->first_key+i)==value) return 1;
    return 0;
}

void x70_stock_override_set_profile(unsigned int id, unsigned int key, int image)
{
    /* A mod choice is never written to the stock setting. */
    if (!mod_profile_value(stock_override(id), key)) x70_settings_profile_stock(id, key, image);
}

unsigned int x70_stock_override_lookup(int mode, unsigned int id, unsigned int key)
{
    return mod_key(stock_override(id), key) ? 1 : x70_settings_lookup_stock(mode, id, key);
}

int x70_mod_setting_preview(unsigned int id, unsigned int *key)
{
    struct x70_mod_setting_state *state = find(id);
    if (!state || !key) return 0;
    if (x70_qfn_current && x70_qfn_current(id, key)) return 1;
    if (!state->previewing) return 0;
    *key = state->staged;
    return 1;
}
unsigned int x70_mod_setting_current(unsigned int id)
{
    struct x70_mod_setting_state *state = find(id);
    unsigned int key;
    if (refused(id) || !state) return X70_MOD_VALUE_NONE;
    if (x70_qfn_current && x70_qfn_current(id, &key)) return key;
    /* The normalized current callback also refreshes numeric resource words.
     * Keep that UI-thread refresh while serving the separate staged key. */
    key = state->setting->current(state->setting->context);
    return state->previewing ? state->staged : key;
}
static X70_SHARED struct x70_setting_constraint *constraints;
int x70_setting_constraint_register(struct x70_setting_constraint *constraint)
{
    struct x70_setting_constraint *entry;
    if (!constraint || !constraint->disabled) return -22;
    for (entry = constraints; entry; entry = entry->next)
        if (entry == constraint) return 0;
    constraint->next = constraints;
    constraints = constraint;
    return 0;
}

unsigned int x70_setting_constraint_reason(unsigned int id, unsigned int key)
{
    struct x70_setting_constraint *constraint;
    for (constraint = constraints; constraint; constraint = constraint->next)
        if (constraint->reason && constraint->disabled(id, key)) return constraint->reason;
    return 0;
}

static int setting_availability(unsigned int id, unsigned int key)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    unsigned int i, count;
    int status;
    /* A mod page's id is also the parent id of its declared rows. Those
     * pairs own visibility, before interpreting a key as this id's value. */
    state = by_row[row_slot(id, key)];
    if (state) {
        const struct x70_mod_setting *row = state->setting;
        return row->row_status ? row->row_status(row->context) : 0;
    }
    if (x70_qfn_catalog_availability && x70_qfn_catalog_availability(id, key, &status)) return status;
    if (mod_key(stock_override(id), key)) {
        const struct x70_persistent_stock_choice *override = stock_override(id);
        return override->status ? override->status(override->context, key) : 0;
    }
    if (refused(id)) return X70_QFN_CHILD_HIDDEN;
    if (id >= X70_MOD_SETTING_FIRST && id < X70_MOD_SETTING_LIMIT) {
        if (!setting) return X70_QFN_CHILD_HIDDEN;
        count = setting->count(setting->context);
        for (i = 0; i < count; ++i)
            if (key == setting->key(setting->context, i))
                return setting->value_status ? setting->value_status(setting->context, key) : 0;
        return X70_QFN_CHILD_HIDDEN;
    }
    return x70_settings_availability_stock(id, key);
}
static int availability(unsigned int id, unsigned int key)
{
    struct x70_setting_constraint *constraint;
    int status = setting_availability(id, key);
    if (status >= 2) return status;
    for (constraint = constraints; constraint; constraint = constraint->next)
        if (constraint->disabled(id, key)) return 2;
    return status;
}
int x70_mod_setting_availability(unsigned int id, unsigned int key)
{
    /* ponytail: one UI task fills the cache; a call from another task while
     * a scope is open may read its answers (layout-time staleness at most). */
    unsigned int slot = (id * 31u + key) & (AVAILABILITY_SLOTS - 1), epoch;
    int status;
    if (!availability_open || availability_uncached) return availability(id, key);
    if (availability_cache[slot].epoch == availability_epoch &&
        availability_cache[slot].id == id && availability_cache[slot].key == key)
        return availability_cache[slot].status;
    epoch = availability_epoch;
    status = availability(id, key);
    /* A nested query may have applied a setting: keep only current answers. */
    if (epoch == availability_epoch) {
        availability_cache[slot].epoch = 0;
        availability_cache[slot].id = id;
        availability_cache[slot].key = key;
        availability_cache[slot].status = status;
        availability_cache[slot].epoch = epoch;
    }
    return status;
}
int x70_mod_setting_override(unsigned int event, unsigned int id)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    (void)event;
    return refused(id) || !setting || (setting->row_status && setting->row_status(setting->context) >= 2);
}
void x70_mod_setting_apply(unsigned int id, unsigned int key)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    if (refused(id)) return;
    availability_changed();
    if (setting && x70_qfn_apply && x70_qfn_apply(id, key)) return;
    if (setting && setting->apply &&
        (!setting->row_status || setting->row_status(setting->context) < 2) &&
        x70_mod_setting_availability(id, key) < 2) {
        if (x70_settings_preview_is_ordinary(id)) {
            unsigned int previous = state->previewing ? state->staged : setting->current(setting->context);
            if (!state->previewing) state->previous = previous;
            state->staged = key;
            state->previewing = 1;
            if (key != previous && setting->staged_changed)
                setting->staged_changed(setting->context, key);
            return;
        }
        setting->apply(setting->context, key);
    }
}
void x70_mod_setting_set_profile(unsigned int id, unsigned int key, int image)
{
    /* A defensive boundary for direct writer callers. No mod custom images. */
    if (image == 0) x70_mod_setting_apply(id, key);
}
int x70_mod_setting_choice_view_open(unsigned int id, unsigned int capacity,
    struct x70_mod_setting_choice_view *view)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    unsigned int i, j, count;
    if (view) {
        view->setting = 0;
        view->count = 0;
    }
    if (!setting || !view) return -1;
    count = setting->count(setting->context);
    if (!capacity || count >= capacity) return -1;
    /* Validate before changing output. Common choice sources have one
     * leading blank followed by monotonic keys: prove uniqueness in one pass.
     * Arbitrarily ordered sources retain the complete duplicate check. */
    {
        unsigned int first = 0, previous = 0, monotonic = 1;
        int direction = 0;
        for (i = 0; i < count; ++i) {
            unsigned int key = setting->key(setting->context, i);
            if (key == X70_MOD_VALUE_NONE) return -1;
            if (!i) first = key;
            else {
                if (key == first) return -1;
                if (i > 1) {
                    int next = key > previous ? 1 : -1;
                    if (key == previous) return -1;
                    if (direction && next != direction) monotonic = 0;
                    direction = next;
                }
            }
            previous = key;
        }
        if (!monotonic) for (i = 2; i < count; ++i)
            for (j = 1; j < i; ++j)
                if (setting->key(setting->context, j) == setting->key(setting->context, i)) return -1;
    }
    view->setting = setting;
    view->count = count;
    return 0;
}

int x70_mod_setting_choice_view_row(const struct x70_mod_setting_choice_view *view,
    unsigned int index, struct x70_mod_setting_choice_row *row)
{
    const struct x70_mod_setting *setting;
    if (!view || !view->setting || !row || index >= view->count) return -1;
    setting = view->setting;
    row->key = setting->key(setting->context, index);
    row->resource = setting->resource(setting->context, index);
    return 0;
}

unsigned int x70_mod_setting_choice_view_value_resource(
    const struct x70_mod_setting_choice_view *view,
    const struct x70_mod_setting_choice_row *row)
{
    const struct x70_mod_setting *setting;
    if (!view || !view->setting || !row) return 0;
    setting = view->setting;
    return setting->value_resource ?
        setting->value_resource(setting->context, row->key) : row->resource;
}

int x70_mod_setting_choices(unsigned int id, x70_qfn_child *children,
                           x70_qfn_record *records, unsigned int capacity, int card)
{
    struct x70_mod_setting_choice_view view;
    struct x70_mod_setting_choice_row row;
    unsigned int i, j, count;
    if (!children || !records ||
        x70_mod_setting_choice_view_open(id, capacity, &view)) return -1;
    count = view.count;
    for (i = 0; i < count; ++i) {
        if (x70_mod_setting_choice_view_row(&view, i, &row)) return -1;
        children[i].key = row.key;
        children[i].node = 0;
        for (j = 0; j < 8; ++j) records[i].word[j] = 0;
        if (!card)
            records[i].word[0] = x70_mod_setting_choice_view_value_resource(&view, &row);
        records[i].word[1] = row.resource;
    }
    if (!count)
        for (j = 0; j < 8; ++j) records[0].word[j] = 0;
    children[count].key = X70_MOD_VALUE_NONE;
    children[count].node = 0;
    return count;
}

/* Mode 1 admits the generic profile-style Apply transaction, which our Apply
 * gate owns. Modes 2/3 request display/capture hardware transactions and are
 * false for these virtual settings. No code-table representation is stored. */
unsigned int x70_mod_setting_lookup(int mode, unsigned int id, unsigned int key)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    if (refused(id)) return 0;
    return mode == 1 && setting && setting->apply &&
        (!setting->row_status || setting->row_status(setting->context) < 2) &&
        x70_mod_setting_availability(id, key) < 2;
}
extern void x70_settings_input_stock(unsigned int event, unsigned int argument, int kind, unsigned int id);
void x70_mod_setting_input(unsigned int event, unsigned int argument, int kind, unsigned int id)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    enum x70_mod_setting_transaction_owner declared_owner, transaction_owner;
    struct x70_mod_setting_stock_id stock_setting;
    if (refused(id) || !state) return;
    declared_owner = setting->native_transaction.owner;
    transaction_owner = declared_owner == X70_MOD_SETTING_STAGED_STOCK ? X70_MOD_SETTING_MOD_RAM : declared_owner;
    stock_setting = setting->native_transaction.setting;
    if (state->previewing && (event == X70_MENU_CODE(0x11) || event == 2)) {
        state->previewing = 0;
        if ((kind == X70_MENU_CODE(0x1d) || kind == X70_MENU_CODE(0x1f)) && setting->apply &&
            (!setting->row_status || setting->row_status(setting->context) < 2) &&
            x70_mod_setting_availability(id, state->staged) < 2) {
            if (state->staged != state->previous) {
                if (declared_owner == X70_MOD_SETTING_STAGED_STOCK &&
                    state->staged < setting->native_transaction.key_limit.value)
                    transaction_owner = X70_MOD_SETTING_WRAPPED_STOCK;
                setting->apply(setting->context, state->staged);
            }
        } else if (setting->staged_discarded)
            setting->staged_discarded(setting->context, state->previous);
    }
    /* Level changes pass the destination node index and previous setting id. */
    if (transaction_owner == X70_MOD_SETTING_WRAPPED_STOCK)
        x70_settings_input_stock(event, argument, kind, stock_setting.value);
}

/* Keep external preview work separate from the native input-copy boundary. */
void x70_stock_choice_finish_preview(unsigned int event, unsigned int menu, int kind, unsigned int id)
{
    unsigned int i;
    if ((event == 2 || event == X70_MENU_CODE(0x11)) && kind >= X70_MENU_CODE(0x1c) && kind <= X70_MENU_CODE(0x1f)) {
        for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i) {
            const struct x70_persistent_stock_choice *owner = x70_stock_choices[i];
            if (stock_preview[i] && owner &&
                (id == owner->setting || (stock_preview[i] == 2 && id == 5 && menu == x70_settings_preview_quick_kind))) {
                if (kind == X70_MENU_CODE(0x1d) || kind == X70_MENU_CODE(0x1f)) {
                    stock_preview[i] = 0;
                    x70_stock_choice_changed(owner->setting);
                } else {
                    unsigned int key = stock_previous[i];
                    x70_stock_choice_restoring(1);
                    if (mod_key(owner, key)) owner->apply(owner->context, key);
                    else owner->clear(owner->context, key);
                    x70_stock_choice_restoring(0);
                    stock_preview[i] = 0;
                }
            }
        }
    }
}

X70_SHARED static struct x70_setting_transaction_observer *transaction_observers;
int x70_setting_transaction_observe(struct x70_setting_transaction_observer *observer)
{
    struct x70_setting_transaction_observer *entry;
    if(!observer || (!observer->beginning && !observer->completed))return -22;
    for(entry=transaction_observers;entry;entry=entry->next)if(entry==observer)return 0;
    observer->next=transaction_observers;
    transaction_observers=observer;
    return 0;
}
/* Preserve every stock input transaction and its direct stock fallback. */
void x70_settings_input_dispatch(unsigned int event, unsigned int menu, int kind, unsigned int id)
{
    struct x70_setting_transaction_observer *observer;
    for(observer=transaction_observers;observer;observer=observer->next)
        if(observer->beginning)observer->beginning(event,menu,kind,id);
    /* The whole reserved window goes to the mod handler, which refuses and
     * records ids past the allocator limit. One range check keeps the shape
     * emulator/viewer/native_choice.py proves (no conditional SP updates). */
    if (id - X70_MOD_SETTING_ID_FIRST < X70_MOD_SETTING_ID_RESERVED_SPAN)
        x70_mod_setting_input(event, menu, kind, id);
    else {
        x70_stock_choice_finish_preview(event,menu,kind,id);
        x70_settings_input_stock(event, menu, kind, id);
    }
    for(observer=transaction_observers;observer;observer=observer->next)
        if(observer->completed)observer->completed(event,menu,kind,id);
}

unsigned int x70_mod_setting_value_resource(unsigned int id, unsigned int key)
{
    struct x70_mod_setting_state *state = find(id);
    const struct x70_mod_setting *setting = state ? state->setting : 0;
    unsigned int i, count;
    if (!setting) return 0;
    if (key == X70_MOD_VALUE_NONE && setting->value_resource)
        return setting->value_resource(setting->context, key);
    count = setting->count(setting->context);
    for (i = 0; i < count; ++i)
        if (setting->key(setting->context, i) == key)
            return setting->value_resource ? setting->value_resource(setting->context, key) : setting->resource(setting->context, i);
    return 0;
}

/* Binding callbacks keep lib/resources independent of X70_MENU_ITEM and SD
 * file types. The adapter owns enum-value/index conversion and persistence. */
#include <stddef.h>
static unsigned int source_logical_count(void *context)
{
    struct x70_mod_setting_binding *binding = context;
    const struct x70_mod_setting_source *source = &binding->source;
    unsigned int count;
    if (!source->choice_count)
        return !!(source->value_resource || source->value_resource_fn || source->value_label || source->value_text);
    count = source->choice_count(source->context);
    if (count > source->choice_capacity) {
        x70_mod_settings_status |= X70_MOD_SETTING_CHOICE_OVERFLOW;
        return source->choice_capacity + 1;
    }
    return count;
}
static unsigned int source_count(void *context)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    return source_logical_count(context) + !!source->choice_count;
}
static unsigned int source_current(void *context)
{
    struct x70_mod_setting_binding *binding = context;
    const struct x70_mod_setting_source *source = &binding->source;
    unsigned int count;
    int current;
    if (source->refresh) source->refresh(source->context);
    count = source_logical_count(context);
    if (!source->choice_count) return count ? 0 : X70_MOD_VALUE_NONE;
    if (count > source->choice_capacity) return X70_MOD_VALUE_NONE;
    current = source->choice_current ? source->choice_current(source->context) : -1;
    return current >= 0 && (unsigned int)current < count ? (unsigned int)current : X70_MOD_VALUE_NONE;
}
static unsigned int source_key(void *context, unsigned int index)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    return source->choice_count ? (index ? index-1 : X70_MOD_VALUE_BLANK) : index;
}
static const char *source_text(const struct x70_text_resource *resource)
{
    const struct x70_mod_setting_binding *binding = (const void *)
        ((const unsigned char *)resource - offsetof(struct x70_mod_setting_binding, value_text));
    const struct x70_mod_setting_source *source = &binding->source;
    return source->value_text ? source->value_text(source->context) : source->value_label;
}
/* A disabled row's value draws in stock's disabled palette, as its label does
 * (MOVIE FILM SIMULATION while F-Log RECORDING is on). */
static int source_text_dimmed(const struct x70_text_resource *resource)
{
    const struct x70_mod_setting_binding *binding = (const void *)
        ((const unsigned char *)resource - offsetof(struct x70_mod_setting_binding, value_text));
    const struct x70_mod_setting_source *source = &binding->source;
    return source->disabled && source->disabled(source->context);
}
static unsigned int source_value(void *context, unsigned int key)
{
    struct x70_mod_setting_binding *binding = context;
    const struct x70_mod_setting_source *source = &binding->source;
    unsigned int resource = source->value_resource_fn ? source->value_resource_fn(source->context) : source->value_resource;
    if (resource) return resource;
    if (source->value_text || source->value_label) return (unsigned int)&binding->value_text;
    if (source->choice_count && key < source_logical_count(context) && key < source->choice_capacity)
        return source->choice_resource(source->context, key);
    return 0;
}
static unsigned int source_resource(void *context, unsigned int index)
{
    struct x70_mod_setting_binding *binding = context;
    const struct x70_mod_setting_source *source = &binding->source;
    if (!source->choice_count) return index ? 0 : source_value(context, 0);
    return index && index-1 < source_logical_count(context) && index-1 < source->choice_capacity ? source->choice_resource(source->context, index-1) : 0;
}
static int source_row_status(void *context)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    if (source->visible && !source->visible(source->context)) return X70_QFN_CHILD_HIDDEN;
    return source->disabled && source->disabled(source->context) ? X70_QFN_CHILD_DISABLED : 0;
}
static int source_value_status(void *context, unsigned int key)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    unsigned int count = source_logical_count(context);
    if (key >= count || (source->choice_count &&
        (count > source->choice_capacity || key >= source->choice_capacity))) return X70_QFN_CHILD_HIDDEN;
    return source->choice_allowed && !source->choice_allowed(source->context, key) ? X70_QFN_CHILD_DISABLED : 0;
}
static void source_apply(void *context, unsigned int key)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    source->choice_apply(source->context, key);
}
static void source_staged_changed(void *context, unsigned int key)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    source->staged_changed(source->context, (int)key);
}
static void source_staged_discarded(void *context, unsigned int key)
{
    const struct x70_mod_setting_source *source = &((struct x70_mod_setting_binding *)context)->source;
    source->staged_discarded(source->context, key == X70_MOD_VALUE_NONE ? -1 : (int)key);
}
int x70_mod_setting_build(struct x70_mod_setting_binding *binding, const void *owner,
                         unsigned int parent_setting, unsigned int row_key,
                         const struct x70_mod_setting_source *source)
{
    unsigned int id, old_parent = 0, old_key = 0;
    if (!binding || !source || !owner || !native_transaction_valid(&source->native_transaction) ||
        (source->choice_count && (!source->choice_resource || !source->choice_capacity ||
                                 source->choice_capacity >= X70_MOD_VALUE_NONE)) ||
        (!source->choice_count && (source->choice_capacity || source->choice_current ||
                                  source->choice_resource || source->choice_allowed || source->choice_apply ||
                                  source->staged_changed || source->staged_discarded)))
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    if (source->choice_count && source->choice_count(source->context) > source->choice_capacity)
        return reject(X70_MOD_SETTING_CHOICE_OVERFLOW);
    if (binding->state.setting && (binding->state.setting != &binding->setting || binding->state.owner != owner))
        return reject(X70_MOD_SETTING_STORAGE_IN_USE);
    if (binding->state.previewing) return reject(X70_MOD_SETTING_BUSY);
    id = binding->state.setting ? binding->state.id : 0;
    if (id) { old_parent = binding->setting.parent_setting; old_key = binding->setting.row_key; }
    if (!id && x70_mod_setting_id_for_owner(owner)) return reject(X70_MOD_SETTING_DUPLICATE);
    binding->source = *source;
    binding->value_text = (struct x70_text_resource) {
        .magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = source_text, .dimmed = source_text_dimmed,
    };
    binding->setting = (struct x70_mod_setting) {
        .id = id, .parent_setting = parent_setting, .row_key = row_key, .context = binding,
        .current = source_current, .count = source_count, .key = source_key, .resource = source_resource,
        .row_status = source_row_status, .value_status = source_value_status,
        .apply = source->choice_apply ? source_apply : 0, .value_resource = source_value,
        .staged_changed = source->staged_changed ? source_staged_changed : 0,
        .staged_discarded = source->staged_discarded ? source_staged_discarded : 0,
        .native_transaction = source->native_transaction,
    };
    if (!id && (x70_mod_setting_register)(&binding->setting, &binding->state, owner)) return -1;
    /* Rebuilding in place keeps its row; only a moved row needs the index
     * rebuilt, which costs a pass over every registered setting. */
    if (id && (old_parent != parent_setting || old_key != row_key)) {
        struct x70_mod_setting_state *state;
        unsigned int i, slot;
        /* A binding may move from its reservation to a real parent, or be
         * rebuilt later. Reindex after changing its descriptor, preserving
         * the list's newest-registration precedence for duplicate pairs. */
        for (i = 0; i < ROW_SLOTS; ++i) by_row[i] = 0;
        for (state = registered; state; state = state->next) {
            slot = row_slot(state->setting->parent_setting, state->setting->row_key);
            if (!by_row[slot]) by_row[slot] = state;
        }
    }
    binding->setting.id = binding->state.id;
    return 0;
}
