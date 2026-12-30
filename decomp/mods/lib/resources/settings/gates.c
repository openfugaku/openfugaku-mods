/* Settings gates as C entry hooks (SETTINGS-GATES.md). Each gate sends mod
 * setting ids and enrolled stock-choice ids to the dispatcher in settings.c
 * and every other id to stock through its entry trampoline. */
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "fm_settings_gates.h"
#include "settings_gates.h"
#include "x70mod_target.h"

/* Translate-form bodies only; the others keep settings_hooks.S. */
#if X70MOD_SETTINGS_TRANSLATE_FORM == 1

extern void x70_settings_input_dispatch(unsigned int event, unsigned int menu, int kind, unsigned int id);
extern void x70_stock_override_apply(unsigned int id, unsigned int key);
extern void x70_stock_override_set_profile(unsigned int id, unsigned int key, int image);
extern unsigned int x70_stock_override_lookup(int mode, unsigned int id, unsigned int key);

X70_SHARED int fm_settings_profile_ready;

/* Every id: a stock parent can name a registered mod row with a low row key,
 * and the dispatcher answers stock ids through x70_settings_availability_stock. */
int fm_settings_availability_gate(unsigned int setting, unsigned int key)
{
    return x70_mod_setting_availability(setting, key);
}

void fm_settings_apply_gate(unsigned int setting, unsigned int key)
{
    switch (fm_settings_gate_routes(setting)) {
    case FM_SETTINGS_ROUTE_MOD: x70_mod_setting_apply(setting, key); return;
    case FM_SETTINGS_ROUTE_CHOICE: x70_stock_override_apply(setting, key); return;
    default: FM_STOCK(ui_apply_setting)(setting, key);
    }
}

void fm_settings_profile_gate(unsigned int setting, unsigned int key, int image)
{
    enum fm_settings_route route = fm_settings_gate_routes(setting);
    if (!fm_settings_profile_ready) {
        /* No mod setting is registered yet: refuse mod ids, keep stock. */
        if (route != FM_SETTINGS_ROUTE_MOD) FM_STOCK(ui_setting_set_current_profile_value)(setting, key, image);
        return;
    }
    switch (route) {
    case FM_SETTINGS_ROUTE_MOD: x70_mod_setting_set_profile(setting, key, image); return;
    case FM_SETTINGS_ROUTE_CHOICE: x70_stock_override_set_profile(setting, key, image); return;
    default: FM_STOCK(ui_setting_set_current_profile_value)(setting, key, image);
    }
}

int fm_settings_override_gate(unsigned int event, unsigned int setting)
{
    if (fm_settings_gate_routes(setting) == FM_SETTINGS_ROUTE_MOD) return x70_mod_setting_override(event, setting);
    return FM_STOCK(overlay_choice_setting_available)(event, setting);
}

unsigned int fm_settings_lookup_gate(int mode, unsigned int setting, unsigned int key)
{
    switch (fm_settings_gate_routes(setting)) {
    case FM_SETTINGS_ROUTE_MOD: return x70_mod_setting_lookup(mode, setting, key);
    case FM_SETTINGS_ROUTE_CHOICE: return x70_stock_override_lookup(mode, setting, key);
    default: return FM_STOCK(ui_setting_lookup_available)(mode, setting, key);
    }
}

/* Transaction observers and preview finishing run for every id. */
void fm_settings_input_gate(unsigned int event, unsigned int argument, int kind, unsigned int setting)
{
    x70_settings_input_dispatch(event, argument, kind, setting);
}

unsigned int fm_settings_translate_gate(int phase, unsigned int menu_key, int setting)
{
    unsigned int value;
    if (fm_settings_return_value(phase, menu_key, setting, &value)) return value;
    if (fm_settings_translate_current(phase, menu_key, setting, &value)) return value;
    return FM_STOCK(ui_translate_setting_value)(phase, menu_key, setting);
}

/* Stock reads and writes for the dispatcher and mods, past the gates. */
int x70_settings_availability_stock(unsigned int setting, unsigned int key)
{
    return FM_STOCK(ui_setting_availability)(setting, key);
}

void x70_settings_apply_stock(unsigned int setting, unsigned int key)
{
    FM_STOCK(ui_apply_setting)(setting, key);
}

void x70_settings_profile_stock(unsigned int setting, unsigned int key, int image)
{
    FM_STOCK(ui_setting_set_current_profile_value)(setting, key, image);
}

unsigned int x70_settings_lookup_stock(int mode, unsigned int setting, unsigned int key)
{
    return FM_STOCK(ui_setting_lookup_available)(mode, setting, key);
}

void x70_settings_input_stock(unsigned int event, unsigned int argument, int kind, unsigned int setting)
{
    FM_STOCK(ui_menu_update_input_state)(event, argument, kind, setting);
}

#endif
