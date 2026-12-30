/* Private mod settings, enabled by lib/menu through resources/settings. */
#ifndef X70_MOD_SETTINGS_H
#define X70_MOD_SETTINGS_H
#include "x70_resources.h"
#include "x70_mod_setting_ids.h"
#include "x70_stock_choice_limits.h"

#define X70_MOD_SETTING_FIRST 0x7000u
/* Leave room for catalog rows and the seventeen native Q/Fn views. */
#define X70_MOD_SETTING_LIMIT 0x7200u
/* The allocator range and the gates' routed range (x70_mod_setting_ids.h)
 * must match exactly, or ids past a narrower gate fall through to stock. */
typedef char x70_mod_setting_gate_range_matches[
    (X70_MOD_SETTING_FIRST == X70_MOD_SETTING_ID_FIRST &&
     X70_MOD_SETTING_LIMIT == X70_MOD_SETTING_ID_FIRST + X70_MOD_SETTING_ID_SPAN &&
     X70_MOD_SETTING_ID_SPAN <= X70_MOD_SETTING_ID_RESERVED_SPAN) ? 1 : -1];
#define X70_MOD_VALUE_NONE 0x7ffffffeu
#define X70_MOD_VALUE_BLANK 0x7ffffffdu /* hidden record 0: stock's failed-lookup fallback */

enum x70_mod_setting_transaction_owner {
    X70_MOD_SETTING_MOD_RAM,
    X70_MOD_SETTING_WRAPPED_STOCK,
    X70_MOD_SETTING_STAGED_STOCK,
};
struct x70_mod_setting_stock_id { unsigned int value; };
struct x70_mod_setting_stock_key_limit { unsigned int value; };
struct x70_mod_setting_native_transaction {
    enum x70_mod_setting_transaction_owner owner;
    struct x70_mod_setting_stock_id setting;
    /* STAGED_STOCK replays close after a changed accepted native-prefix Apply returns. */
    struct x70_mod_setting_stock_key_limit key_limit;
};
struct x70_mod_setting {
    unsigned int id;
    unsigned int parent_setting, row_key;
    void *context;
    unsigned int (*current)(void *context); /* owner's committed key */
    unsigned int (*count)(void *context);
    unsigned int (*key)(void *context, unsigned int index);
    unsigned int (*resource)(void *context, unsigned int index);
    int (*row_status)(void *context); /* stock status: 0 enabled, 2 disabled, 3 hidden */
    int (*value_status)(void *context, unsigned int key);
    void (*apply)(void *context, unsigned int key); /* commit, or Apply outside an ordinary popup */
    unsigned int (*value_resource)(void *context, unsigned int key); /* optional parent/card value */
    void (*staged_changed)(void *context, unsigned int key); /* notification only */
    void (*staged_discarded)(void *context, unsigned int previous); /* entry committed key */
    struct x70_mod_setting_native_transaction native_transaction;
};
/* Internal logical-choice view shared by native row writers. Open validates
 * the complete key sequence and snapshots its count; the setting descriptor
 * remains owned by the permanent registration. */
struct x70_mod_setting_choice_view {
    const struct x70_mod_setting *setting;
    unsigned int count;
};
struct x70_mod_setting_choice_row {
    unsigned int key;
    unsigned int resource;
};
/* One state per declaration: no registry array, allocation, or fixed row cap.
 * Zero-initialize once; keep it and its descriptor for the mod's lifetime.
 * A state cannot be reused for another declaration. Fields are library-private. */
struct x70_mod_setting_state {
    const struct x70_mod_setting *setting;
    struct x70_mod_setting_state *next;
    const void *owner;
    unsigned int id, staged, previewing, previous;
};
enum x70_mod_setting_error {
    X70_MOD_SETTING_BAD_DECLARATION = 1,
    X70_MOD_SETTING_DUPLICATE = 2,
    X70_MOD_SETTING_STORAGE_IN_USE = 4,
    X70_MOD_SETTING_IDS_EXHAUSTED = 8,
    X70_MOD_SETTING_CHOICE_OVERFLOW = 16,
    X70_MOD_SETTING_BUSY = 32,
};
extern unsigned int x70_mod_settings_status, x70_mod_settings_count;
/* Ids in X70_MOD_SETTING_LIMIT..ID_FIRST+ID_RESERVED_SPAN-1 reaching a settings
 * gate or dispatcher are refused (unregistered answer, no stock call) and
 * counted here, with the latest such id. Nonzero means a bug: the allocator
 * never hands these out. */
extern unsigned int x70_mod_setting_refusals, x70_mod_setting_refused_id;
/* Gate query for targets that keep native behavior for unowned ids: nonzero
 * for a registered id; records (and returns 0 for) a refused reserved id. */
int x70_mod_setting_gate_owns(unsigned int id);
/* Declarations and resource objects live in the mod region for its lifetime.
 * Ids are unique; failed registrations leave the registry unchanged.
 * Ordinary popup entry/movement stage in library RAM; current() dispatch
 * serves that staged key. Stock close kinds 0x1d/0x1f commit a changed value
 * once, 0x1c/0x1e discard it. Q preview requires the separate researched API. */
int x70_mod_setting_register(const struct x70_mod_setting *setting,
                            struct x70_mod_setting_state *state, const void *owner);
/* Source-compatible prototype shorthand, one declaration per expression.
 * Loops/array declarations use the function directly with one state per row.
 * No additional init records or stock hook words are emitted. */
#define x70_mod_setting_register(declaration) ({ \
    static X70_SHARED struct x70_mod_setting_state x70_setting_call_state; \
    const struct x70_mod_setting *x70_setting_call_declaration = (declaration); \
    (x70_mod_setting_register)(x70_setting_call_declaration, &x70_setting_call_state, x70_setting_call_declaration); \
})
unsigned int x70_mod_setting_id_for_owner(const void *owner); /* 0 if unregistered */
unsigned int x70_mod_setting_current(unsigned int id);
int x70_mod_setting_is_registered(unsigned int id);
/* Confirm that a registered setting owns this native parent and row key. */
int x70_mod_setting_owns_row(unsigned int id, unsigned int parent, unsigned int key);
/* Observe a pending popup/Q transaction without committing or changing it. */
int x70_mod_setting_preview(unsigned int id, unsigned int *key);
/* Permanent, caller-owned restrictions refine stock or mod row policy.
 * Return nonzero to disable a row/value. They cannot enable hidden values. */
struct x70_setting_constraint {
    int (*disabled)(unsigned int id, unsigned int key);
    /* Artwork a row it disables shows in place of its value, saying why, as
     * stock shows face detection on PHOTOMETRY; 0 for none. */
    unsigned int reason;
    struct x70_setting_constraint *next;
};
int x70_setting_constraint_register(struct x70_setting_constraint *constraint);
/* The reason of the first constraint with one that disables (id, key), or 0. */
unsigned int x70_setting_constraint_reason(unsigned int id, unsigned int key);
int x70_mod_setting_availability(unsigned int id, unsigned int key);
/* Between enter 1 and enter 0, availability answers bypass the layout cache:
 * for a query whose constraints answer differently from an ordinary one. */
void x70_mod_setting_availability_uncached(int enter);
/* While open (one UI-task layout pass), availability answers repeat from a
 * cache that opening and every setting application here clear. */
void x70_mod_setting_availability_scope(int open);
unsigned int x70_mod_setting_lookup(int mode, unsigned int id, unsigned int key);
void x70_mod_setting_input(unsigned int event, unsigned int argument, int kind, unsigned int id);
/* UI-task boundaries for native transaction adapters. Caller storage is
 * permanent; register during initialization. An adapter can finish a native
 * prefix before the shared private setting commits, then observe completion. */
struct x70_setting_transaction_observer {
    struct x70_setting_transaction_observer *next;
    void (*beginning)(unsigned int event,unsigned int menu,int kind,unsigned int id);
    void (*completed)(unsigned int event,unsigned int menu,int kind,unsigned int id);
};
int x70_setting_transaction_observe(struct x70_setting_transaction_observer *observer);

int x70_mod_setting_override(unsigned int event, unsigned int id);
void x70_mod_setting_apply(unsigned int id, unsigned int key);
void x70_mod_setting_set_profile(unsigned int id, unsigned int key, int image);
unsigned int x70_mod_setting_value_resource(unsigned int id, unsigned int key);
/* `capacity` is the child-row capacity including its terminator. The view
 * contains logical choices only; each target writer supplies its own rows and
 * record layout. Value-resource lookup is lazy and falls back to row resource. */
int x70_mod_setting_choice_view_open(unsigned int id, unsigned int capacity,
    struct x70_mod_setting_choice_view *view);
int x70_mod_setting_choice_view_row(const struct x70_mod_setting_choice_view *view,
    unsigned int index, struct x70_mod_setting_choice_row *row);
unsigned int x70_mod_setting_choice_view_value_resource(
    const struct x70_mod_setting_choice_view *view,
    const struct x70_mod_setting_choice_row *row);
/* Extra stock choices must declare persistent names. No raw registration API.
 * Names survive reordered menu keys and different mod selections. The framework
 * owns SD saves, boot restore and native picker rollback. Custom-setting scope
 * is derived from the stock profile-copy routine, never from a declaration. */
struct x70_persistent_stock_choice {
    unsigned int setting, first_key, key_count;
    const char *settings_key;
    const char *const *value_names;
    void *context;
    unsigned int (*current)(void *context);
    void (*apply)(void *context, unsigned int key);
    void (*clear)(void *context, unsigned int key);
    int (*status)(void *context, unsigned int key);
    /* Optional logical selection while current() exposes an effective fallback. */
    unsigned int (*remembered)(void *context);
    /* Native profile code when it differs from the exposed menu key. */
    unsigned int (*profile_value)(void *context, unsigned int key);
    /* What FUJIMOD's option list draws beside the choice when its record's
     * artwork word holds text stock draws itself: a bitmap resource id or a
     * stock icon glyph, 0 for none. */
    unsigned int (*artwork)(void *context, unsigned int key);
    /* Pixels a mod's own artwork (X70_BITMAP_RESOURCE) draws tall, where
     * stock's pictures in the same list are smaller than a menu row's icon;
     * 0: as tall as a menu row's. Stock artwork keeps its own margin. */
    unsigned int artwork_height;
};
_Static_assert(sizeof(void *) != 4 || sizeof(struct x70_persistent_stock_choice) == 14 * 4,
               "check_stock_choice_persistence in decomp/tools/mod.py reads these fields");
unsigned int x70_stock_choice_artwork(unsigned int setting, unsigned int key);
unsigned int x70_stock_choice_artwork_height(unsigned int setting, unsigned int key);
/* A mod owns this key through its persistent stock-choice declaration. */
int x70_stock_choice_is_extension(unsigned int setting, unsigned int key);
#define X70_STOCK_CHOICE(name, setting_id, first, persistent_key, names, ...) \
    typedef char name##_key_required[(sizeof("" persistent_key) > 1 && sizeof("" persistent_key) <= X70_STOCK_CHOICE_SETTING_MAX + 1) ? 1 : -1]; \
    typedef char name##_values_required[((sizeof(names) / sizeof((names)[0])) > 0 && \
        !__builtin_types_compatible_p(__typeof__(names), __typeof__(&(names)[0]))) ? 1 : -1]; \
    static const struct x70_persistent_stock_choice name = { \
        .setting=(setting_id), .first_key=(first), \
        .key_count=sizeof(names) / sizeof((names)[0]), \
        .settings_key=(persistent_key), .value_names=(names), __VA_ARGS__ }; \
    static const unsigned int name##_persistence[] \
        __attribute__((used,aligned(4),section(".x70mod.stock_choices"))) = { \
            (unsigned int)&name, sizeof(name) }; \
    static int name##_register(void) { \
        extern int x70_stock_choice_enroll(const struct x70_persistent_stock_choice *); \
        return x70_stock_choice_enroll(&name); \
    }

/* Menu-independent normalized view; the future lib/menu adapter translates
 * X70_MENU_ITEM callbacks into these. Choice keys are indices, not row keys
 * or the enum values stored in an SD file. Resources are stable per index. */
struct x70_mod_setting_source {
    void *context;
    int (*visible)(void *context);
    /* Nonzero: the row is shown in stock's disabled style and the cursor
     * skips it (a section heading). */
    int (*disabled)(void *context);
    unsigned int choice_capacity;
    unsigned int (*choice_count)(void *context);
    int (*choice_current)(void *context);
    unsigned int (*choice_resource)(void *context, unsigned int index);
    int (*choice_allowed)(void *context, unsigned int index);
    void (*choice_apply)(void *context, unsigned int index);
    unsigned int value_resource;
    unsigned int (*value_resource_fn)(void *context);
    const char *value_label;
    const char *(*value_text)(void *context);
    /* UI-thread resource-word refresh at current dispatch; never change keys
     * or ordering of an active popup. ASCII resources already read live text. */
    void (*refresh)(void *context);
    /* Logical indices; -1 means the committed value was unset on entry.
     * Notifications only; the consumer owns preview and restoration. */
    void (*staged_changed)(void *context, int index);
    void (*staged_discarded)(void *context, int previous);
    struct x70_mod_setting_native_transaction native_transaction;
};
struct x70_mod_setting_binding {
    struct x70_mod_setting setting;
    struct x70_mod_setting_state state;
    struct x70_mod_setting_source source;
    struct x70_text_resource value_text;
};
/* Caller storage is one binding per declared item (or an array sized from
 * its declaration count). Build once after opener/context installation.
 * Refresh keeps its auto id; an active popup refuses a descriptor refresh.
 * Parent/card value resources honour resource > ASCII > choice-name priority.
 * Text uses the embedded permanent resource; no never-freed pool allocation.
 * Choice tables include a hidden blank record at index 0: allocate capacity
 * choice_capacity+2 children and choice_capacity+1 records. Public keys and
 * apply callbacks remain the logical indices 0..choice_count-1. */
int x70_mod_setting_build(struct x70_mod_setting_binding *binding, const void *owner,
                         unsigned int parent_setting, unsigned int row_key,
                         const struct x70_mod_setting_source *source);
#endif
