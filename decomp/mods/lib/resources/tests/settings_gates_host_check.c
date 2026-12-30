/* The settings gates and the translate-form current value against fake stock
 * entry trampolines and the real dispatcher (settings.c). */
#include <assert.h>
#include "x70_mod_settings.h"
#include "x70_settings_preview.h"
#include "x70_qfn_tree.h"
#include "fm_settings_gates.h"
#include "../settings/settings_gates.h"

int x70_stock_choice_enroll(const struct x70_persistent_stock_choice *choice);
unsigned int x70_settings_current_stock(unsigned int id);

/* Host x70mod_target.h: switch cases 5..68; id 6 takes the default case and
 * displays purely, id 7 has its own impure case, id 8 its own pure case. */
enum { DEFAULT_CASE = 6, IMPURE_CASE = 7, PURE_CASE = 8, OUTSIDE = 0x300 };

static struct {
    unsigned int calls, phase, key, setting, image, mode, event, value;
} stock;

static void record(unsigned int phase, unsigned int key, unsigned int setting)
{
    ++stock.calls;
    stock.phase = phase;
    stock.key = key;
    stock.setting = setting;
}

int fm_stock_ui_setting_availability(unsigned int setting, unsigned int key)
{
    record(0, key, setting);
    return 2;
}

void fm_stock_ui_apply_setting(unsigned int setting, unsigned int key)
{
    record(0, key, setting);
}

void fm_stock_ui_setting_set_current_profile_value(unsigned int setting, unsigned int key, int image)
{
    record(0, key, setting);
    stock.image = (unsigned int)image;
}

int fm_stock_overlay_choice_setting_available(unsigned int event, unsigned int setting)
{
    record(0, 0, setting);
    stock.event = event;
    return 5;
}

unsigned int fm_stock_ui_setting_lookup_available(int mode, unsigned int setting, unsigned int key)
{
    record(0, key, setting);
    stock.mode = (unsigned int)mode;
    return 9;
}

void fm_stock_ui_menu_update_input_state(unsigned int event, unsigned int argument, int kind, unsigned int setting)
{
    record((unsigned int)kind, argument, setting);
    stock.event = event;
}

unsigned int fm_stock_ui_translate_setting_value(int phase, unsigned int menu_key, int setting)
{
    record((unsigned int)phase, menu_key, (unsigned int)setting);
    return 0x40 + (unsigned int)setting;
}

/* The menu's parent-return value wins over every other answer. */
int x70_menu_setting_return_value(int phase, unsigned int menu_key, int setting, unsigned int *value)
{
    (void)phase;
    if (setting != 0x123) return 0;
    *value = menu_key;
    return 1;
}

int x70_settings_preview_context(unsigned int id) { (void)id; return 0; }
int x70_settings_preview_is_ordinary(unsigned int id) { (void)id; return 0; }
const unsigned int x70_settings_preview_quick_kind = 0xffffffffu;
int x70_qfn_catalog_availability(unsigned int parent, unsigned int key, int *status)
{
    (void)parent;
    (void)key;
    (void)status;
    return 0;
}
void x70_stock_choice_changed(unsigned int setting) { (void)setting; }
void x70_stock_choice_restoring(int restoring) { (void)restoring; }

/* One mod setting with keys 0 and 1. */
static unsigned int mod_value = 1, mod_applied = 0xffffffffu;
static unsigned int mod_current(void *context) { (void)context; return mod_value; }
static unsigned int mod_count(void *context) { (void)context; return 2; }
static unsigned int mod_key(void *context, unsigned int index) { (void)context; return index; }
static unsigned int mod_resource(void *context, unsigned int index) { (void)context; return index + 1; }
static void mod_apply(void *context, unsigned int key) { (void)context; mod_applied = key; }
static const struct x70_mod_setting mod_setting = {
    .current = mod_current, .count = mod_count, .key = mod_key, .resource = mod_resource,
    .apply = mod_apply, .native_transaction = {.owner = X70_MOD_SETTING_MOD_RAM},
};
static struct x70_mod_setting_state mod_state;

/* Extra stock choices: keys 0x20..0x21 appended to a stock setting. */
static unsigned int choice_current = 0x20, choice_applied, choice_cleared;
static unsigned int choice_value(void *context) { (void)context; return choice_current; }
static void choice_apply(void *context, unsigned int key) { (void)context; choice_applied = key; }
static void choice_clear(void *context, unsigned int key) { (void)context; choice_cleared = key; }
static const char *const names[] = {"EXTRA A", "EXTRA B"};
static const struct x70_persistent_stock_choice default_choice = {
    .setting = DEFAULT_CASE, .first_key = 0x20, .key_count = 2, .settings_key = "default-choice",
    .value_names = names, .current = choice_value, .apply = choice_apply, .clear = choice_clear,
};
static const struct x70_persistent_stock_choice specific_choice = {
    .setting = IMPURE_CASE, .first_key = 0x20, .key_count = 2, .settings_key = "specific-choice",
    .value_names = names, .current = choice_value, .apply = choice_apply, .clear = choice_clear,
};

int main(void)
{
    unsigned int id;

    assert((x70_mod_setting_register)(&mod_setting, &mod_state, &mod_setting) == 0);
    id = x70_mod_setting_id_for_owner(&mod_setting);
    assert(id >= X70_MOD_SETTING_FIRST && id < X70_MOD_SETTING_LIMIT);

    /* Routing. */
    assert(fm_settings_gate_routes(id) == FM_SETTINGS_ROUTE_MOD);
    assert(fm_settings_gate_routes(0x7800) == FM_SETTINGS_ROUTE_MOD);
    assert(fm_settings_gate_routes(DEFAULT_CASE) == FM_SETTINGS_ROUTE_STOCK);

    /* A mod id's current value for every phase, without stock. */
    stock.calls = 0;
    assert(fm_settings_translate_gate(1, 0x99, (int)id) == 1);
    assert(fm_settings_translate_gate(0xe, 0x99, (int)id) == 1);
    assert(fm_settings_translate_gate(3, 0, (int)id) == 1);
    assert(stock.calls == 0);
    /* An unallocated reserved id is refused and recorded, not sent to stock. */
    assert(fm_settings_translate_gate(1, 0, 0x7800) == X70_MOD_VALUE_NONE);
    assert(x70_mod_setting_refused_id == 0x7800 && stock.calls == 0);
    /* A stock id reaches stock with its phase and row key. */
    assert(fm_settings_translate_gate(0xe, 0x55, PURE_CASE) == 0x40 + PURE_CASE);
    assert(stock.calls == 1 && stock.phase == 0xe && stock.key == 0x55 && stock.setting == PURE_CASE);
    assert(fm_settings_translate_gate(1, 0x77, 0x123) == 0x77);

    /* An extra choice attaches only to a default-case setting. */
    assert(fm_settings_choice_attachable(DEFAULT_CASE) && fm_settings_choice_attachable(OUTSIDE));
    assert(!fm_settings_choice_attachable(IMPURE_CASE) && !fm_settings_choice_attachable(PURE_CASE));
    assert(x70_stock_choice_enroll(&specific_choice) == -1);
    assert(x70_mod_settings_status & X70_MOD_SETTING_BAD_DECLARATION);
    assert(fm_settings_gate_routes(IMPURE_CASE) == FM_SETTINGS_ROUTE_STOCK);
    assert(x70_stock_choice_enroll(&default_choice) == 0);
    assert(fm_settings_gate_routes(DEFAULT_CASE) == FM_SETTINGS_ROUTE_CHOICE);

    /* Selected: the owner's mod key; not selected: stock, with its phase and key. */
    stock.calls = 0;
    assert(fm_settings_translate_gate(1, 0x66, DEFAULT_CASE) == 0x20);
    assert(stock.calls == 0);
    choice_current = 3;
    assert(fm_settings_translate_gate(1, 0x66, DEFAULT_CASE) == 0x40 + DEFAULT_CASE);
    assert(stock.calls == 1 && stock.phase == 1 && stock.key == 0x66);

    /* Stock's own current value: the display phase with no row key where pure. */
    stock.calls = 0;
    assert(x70_settings_current_stock(PURE_CASE) == 0x40 + PURE_CASE);
    assert(stock.calls == 1 && stock.phase == 1 && stock.key == 0 && stock.setting == PURE_CASE);
    assert(x70_settings_current_stock(IMPURE_CASE) == X70_MOD_VALUE_NONE);
    assert(x70_settings_current_stock(OUTSIDE) == 0x40 + OUTSIDE);
    assert(stock.calls == 2);

    /* Apply: mod, extra choice and stock routes. */
    stock.calls = 0;
    fm_settings_apply_gate(id, 0);
    assert(mod_applied == 0 && stock.calls == 0);
    fm_settings_apply_gate(DEFAULT_CASE, 0x21);
    assert(choice_applied == 0x21 && stock.calls == 0);
    fm_settings_apply_gate(DEFAULT_CASE, 2);
    assert(choice_cleared == 2 && stock.calls == 1 && stock.setting == DEFAULT_CASE && stock.key == 2);
    fm_settings_apply_gate(PURE_CASE, 4);
    assert(stock.calls == 2 && stock.setting == PURE_CASE && stock.key == 4);

    /* Profile writes: before boot, mod ids are refused and stock ids kept. */
    stock.calls = 0;
    mod_applied = 0xffffffffu;
    fm_settings_profile_gate(id, 1, 0);
    assert(stock.calls == 0 && mod_applied == 0xffffffffu);
    fm_settings_profile_gate(DEFAULT_CASE, 0x21, 0);
    assert(stock.calls == 1 && stock.key == 0x21);
    fm_settings_profile_ready = 1;
    fm_settings_profile_gate(id, 1, 0);
    assert(mod_applied == 1 && stock.calls == 1);
    fm_settings_profile_gate(DEFAULT_CASE, 0x21, 0);
    assert(stock.calls == 1);
    fm_settings_profile_gate(DEFAULT_CASE, 2, 1);
    assert(stock.calls == 2 && stock.key == 2 && stock.image == 1);

    /* Lookup and overlay choice. */
    assert(fm_settings_lookup_gate(1, id, 0) == 1);
    assert(fm_settings_lookup_gate(1, DEFAULT_CASE, 0x20) == 1);
    assert(fm_settings_lookup_gate(2, PURE_CASE, 3) == 9 && stock.mode == 2);
    assert(fm_settings_override_gate(4, id) == 0);
    assert(fm_settings_override_gate(4, PURE_CASE) == 5 && stock.event == 4);

    /* Availability: the dispatcher answers every id, stock ids through stock. */
    stock.calls = 0;
    assert(fm_settings_availability_gate(id, 1) == 0);
    assert(fm_settings_availability_gate(id, 7) == X70_QFN_CHILD_HIDDEN);
    assert(stock.calls == 0);
    assert(fm_settings_availability_gate(PURE_CASE, 3) == 2 && stock.calls == 1);

    /* Input: stock ids reach the stock input copy. */
    stock.calls = 0;
    fm_settings_input_gate(2, 0x10, 0x1e, PURE_CASE);
    assert(stock.calls == 1 && stock.setting == PURE_CASE && stock.phase == 0x1e && stock.event == 2);
    return 0;
}
