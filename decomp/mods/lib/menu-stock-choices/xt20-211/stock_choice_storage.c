/* The stock-choice section on the X-T20: the current values and the c1..c7
 * custom-profile snapshots, captured after stock copies a native profile and
 * restored when the chooser recalls one. */
#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif
#include "x70mod.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_stock_choices.h"
#include "../../resources/include/x70_mod_settings.h"
#include "xpp_menu_stock.h"
#include "stock_choice_storage.h"
#include "../../settings/generated/stock-choice/stock_choice_storage_profiles.generated.h"
#include <string.h>

extern struct x70_settings_file x70_stock_choice_settings;
extern const struct x70_persistent_stock_choice *x70_stock_choices[];
extern void xpp_menu_stock_suppress(int begin);
extern const struct xpp_menu_stock_rows *xpp_menu_stock_rows_of(unsigned int setting);
int x70_menu_post(void (*callback)(void)) __attribute__((weak));

static X70_SHARED settings_stock_choice_storage_t stored;
static X70_SHARED settings_stock_choices_t profile_copy_values;
static X70_SHARED unsigned int changed_slots;
enum { PROFILE_COPY_OBSERVERS = 4 };
static X70_SHARED xpp_menu_stock_profile_copy_observer_fn *profile_copy_observers[PROFILE_COPY_OBSERVERS];
static X70_SHARED unsigned int profile_copy_active, profile_copy_save_pending, profile_copy_save_posted;
static X70_SHARED unsigned int profile_copy_restore_pending, profile_copy_restore_slot;

#define SLOT_LAYOUT(n)     _Static_assert(sizeof(settings_stock_choice_storage_c##n##_t) == sizeof(settings_stock_choices_t),                    "stock-choice slot schema layout differs");
SLOT_LAYOUT(1) SLOT_LAYOUT(2) SLOT_LAYOUT(3) SLOT_LAYOUT(4) SLOT_LAYOUT(5) SLOT_LAYOUT(6) SLOT_LAYOUT(7)
#undef SLOT_LAYOUT

static void *slot_storage(unsigned int slot)
{
    switch (slot) {
    case 0: return &stored.c1;
    case 1: return &stored.c2;
    case 2: return &stored.c3;
    case 3: return &stored.c4;
    case 4: return &stored.c5;
    case 5: return &stored.c6;
    case 6: return &stored.c7;
    default: return 0;
    }
}

static void save_profile_copy_choices(void)
{
    profile_copy_save_posted = 0;
    if (!profile_copy_save_pending) return;
    profile_copy_save_pending = 0;
    FM_NativeSettingsRequestSave(&x70_stock_choice_settings, 0);
}

static void post_profile_copy_save(void)
{
    if (!profile_copy_save_pending || profile_copy_save_posted) return;
    if (x70_menu_post) {
        profile_copy_save_posted = 1;
        if (x70_menu_post(save_profile_copy_choices) < 0) save_profile_copy_choices();
    } else save_profile_copy_choices();
}

static int slot_item_index(const settings_stock_choices_t *values, const char *setting)
{
    unsigned int i, count = values->values.n;
    if (count > sizeof values->values.items / sizeof values->values.items[0])
        count = sizeof values->values.items / sizeof values->values.items[0];
    for (i = 0; i < count; ++i)
        if (!strcmp(values->values.items[i].setting, setting)) return (int)i;
    return -1;
}

static void slot_remove(settings_stock_choices_t *values, unsigned int index)
{
    unsigned int count = values->values.n;
    if (count > sizeof values->values.items / sizeof values->values.items[0])
        count = sizeof values->values.items / sizeof values->values.items[0];
    if (index >= count) return;
    memmove(&values->values.items[index], &values->values.items[index + 1],
            (count - index - 1) * sizeof values->values.items[0]);
    memset(&values->values.items[--count], 0, sizeof values->values.items[0]);
    values->values.n = count;
}

static const char *choice_value(const struct x70_persistent_stock_choice *choice, unsigned int key)
{
    const struct xpp_menu_stock_rows *rows = xpp_menu_stock_rows_of(choice->setting);
    const struct xpp_stock_binding *binding = rows ? rows->binding : 0;
    if (binding && binding->encode_choice) return binding->encode_choice(key);
    if (key - choice->first_key < choice->key_count) return choice->value_names[key - choice->first_key];
    return 0;
}

/* A global setting (one value for every custom slot) stays out of the slot copies. */
static int profile_choice(const struct x70_persistent_stock_choice *choice)
{
    if (!choice) return 0;
    const struct xpp_menu_stock_rows *rows = xpp_menu_stock_rows_of(choice->setting);
    return !rows || (!rows->binding->global_setting && !rows->binding->session_only);
}

static void capture_slot(unsigned int slot)
{
    settings_stock_choices_t *values = &profile_copy_values;
    void *storage = slot_storage(slot);
    unsigned int i;
    int changed = 0;
    if (!storage) return;
    memcpy(values, storage, sizeof *values);
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        settings_stock_choices_values_item_t *item;
        unsigned int key;
        int index;
        const char *value;
        if (!profile_choice(choice)) continue;
        index = slot_item_index(values, choice->settings_key);
        key = choice->current(choice->context);
        value = choice_value(choice, key);
        if (!value || !value[0]) {
            if (index >= 0) {
                slot_remove(values, (unsigned int)index);
                changed = 1;
            }
            continue;
        }
        if (index < 0) {
            if (values->values.n >= sizeof values->values.items / sizeof values->values.items[0]) {
                xpp_menu_stock_status |= XPP_MENU_STOCK_FILE_FULL;
                continue;
            }
            index = (int)values->values.n++;
            changed = 1;
        }
        item = &values->values.items[index];
        if (strcmp(item->value, value) || item->stock) changed = 1;
        memset(item, 0, sizeof *item);
        strcpy(item->setting, choice->settings_key);
        strcpy(item->value, value);
    }
    if (changed) {
        memcpy(storage, values, sizeof *values);
        changed_slots |= 1u << slot;
        stock_choice_storage_request_save();
    }
}

static void clear_choice(const struct x70_persistent_stock_choice *choice)
{
    xpp_menu_stock_suppress(1);
    choice->clear(choice->context, X70_MOD_VALUE_NONE);
    xpp_menu_stock_suppress(0);
}

static void restore_slot(unsigned int slot)
{
    settings_stock_choices_t *values = &profile_copy_values;
    void *storage = slot_storage(slot);
    unsigned int i;
    if (!storage) return;
    memcpy(values, storage, sizeof *values);

    /* A slot's native profile copy owns the stock underlay. Clear every extra choice before
     * restoring any of them so a missing or stale slot value cannot inherit the current menu
     * selection. */
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        if (profile_choice(choice)) clear_choice(choice);
    }

    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        const struct xpp_menu_stock_rows *rows;
        const settings_stock_choices_values_item_t *item;
        const char *current;
        unsigned int key;
        int index;
        if (!profile_choice(choice)) continue;
        index = slot_item_index(values, choice->settings_key);
        if (index < 0) continue;
        item = &values->values.items[index];
        if (!item->value[0]) continue;

        key = x70_stock_choice_value_key(choice, item->value);
        if (key == X70_MOD_VALUE_NONE || key < choice->first_key ||
            key - choice->first_key >= choice->key_count ||
            (choice->status && choice->status(choice->context, key))) continue;
        rows = xpp_menu_stock_rows_of(choice->setting);
        if (!rows || !rows->likes || rows->first_key != choice->first_key ||
            rows->key_count != choice->key_count ||
            x70_settings_current_stock(choice->setting) != rows->likes[key - choice->first_key])
            continue;

        xpp_menu_stock_suppress(1);
        choice->apply(choice->context, key);
        xpp_menu_stock_suppress(0);
        current = choice_value(choice, choice->current(choice->context));
        if (!current || strcmp(current, item->value) ||
            x70_settings_current_stock(choice->setting) != rows->likes[key - choice->first_key])
            clear_choice(choice);
    }

    /* Notify after all choices have reached their final slot state. */
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        if (profile_choice(choice)) x70_stock_choice_changed(choice->setting);
    }
}

static void restore_profile_copy_choices(void)
{
    unsigned int slot;
    if (!profile_copy_restore_pending) return;
    profile_copy_restore_pending = 0;
    slot = profile_copy_restore_slot;
    profile_copy_active = 1;
    restore_slot(slot);
    profile_copy_active = 0;
    post_profile_copy_save();
}

int xpp_menu_stock_profile_copy_observe(xpp_menu_stock_profile_copy_observer_fn *observer)
{
    unsigned int i;
    if (!observer) return -22;
    for (i = 0; i < PROFILE_COPY_OBSERVERS; ++i) {
        if (profile_copy_observers[i] == observer) return 0;
        if (!profile_copy_observers[i]) {
            profile_copy_observers[i] = observer;
            return 0;
        }
    }
    return -1;
}

void xpp_menu_stock_profile_copy_complete(unsigned int source, unsigned int destination, unsigned int kind)
{
    unsigned int i;
    profile_copy_active = 1;
    if (kind == 0 && source == 8 && destination < 7) capture_slot(destination);
    else if (kind == 0 && source < 7 && destination == 8) {
        /* The recall caller applies current inputs after custom_profile_copy returns. Restore
         * choices on the next UI event so their underlay checks see the completed profile. */
        profile_copy_restore_slot = source;
        profile_copy_restore_pending = 1;
        if (!x70_menu_post || x70_menu_post(restore_profile_copy_choices) < 0) {
            profile_copy_restore_pending = 0;
            restore_slot(source);
        }
    }
    for (i = 0; i < PROFILE_COPY_OBSERVERS; ++i)
        if (profile_copy_observers[i]) profile_copy_observers[i](source, destination, kind);
    profile_copy_active = 0;
    post_profile_copy_save();
}

int stock_choice_storage_parse(const char *text, int length, stock_choice_storage_check_t *check)
{
    static settings_stock_choice_storage_t next X70_DATA_REGION_PERSIST(stock_choice_next_profiles);
    unsigned int i;
    if (json_parse_settings_stock_choice_storage_with_len(text, length, &next)) return -22;
    if (check)
        for (i = 0; i < next.current.values.n; ++i)
            if (check(next.current.values.items[i].setting, next.current.values.items[i].value))
                return -22;
    /* A slot captured while the card read was in flight is newer than the
     * document it is about to replace. */
#define MERGE_SLOT(index, member) \
    if (changed_slots & (1u << (index))) memcpy(&next.member, &stored.member, sizeof stored.member)
    MERGE_SLOT(0, c1); MERGE_SLOT(1, c2); MERGE_SLOT(2, c3); MERGE_SLOT(3, c4);
    MERGE_SLOT(4, c5); MERGE_SLOT(5, c6); MERGE_SLOT(6, c7);
#undef MERGE_SLOT
    memcpy(&stored, &next, sizeof stored);
    changed_slots = 0;
    return 0;
}

int stock_choice_storage_emit(struct x70_json_writer *writer)
{
    return json_emit_settings_stock_choice_storage(&stored, 0, writer);
}

unsigned int stock_choice_storage_count(void)
{
    return stored.current.values.n;
}

const char *stock_choice_storage_setting(unsigned int index)
{
    return stored.current.values.items[index].setting;
}

const char *stock_choice_storage_value(unsigned int index)
{
    return stored.current.values.items[index].value;
}

int stock_choice_storage_remember(const char *setting, const char *value)
{
    settings_stock_choice_storage_current_values_item_t *item = 0;
    unsigned int i;
    for (i = 0; i < stored.current.values.n; ++i)
        if (!strcmp(stored.current.values.items[i].setting, setting))
            item = &stored.current.values.items[i];
    if (!item) {
        if (stored.current.values.n == X70_STOCK_CHOICE_CAPACITY) return -1;
        item = &stored.current.values.items[stored.current.values.n++];
    }
    memset(item, 0, sizeof *item);
    strcpy(item->setting, setting);
    strcpy(item->value, value);
    return 0;
}

void stock_choice_storage_request_save(void)
{
    if (profile_copy_active) profile_copy_save_pending = 1;
    else FM_NativeSettingsRequestSave(&x70_stock_choice_settings, 0);
}

