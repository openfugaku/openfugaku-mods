/* Translate form (SETTINGS-GATES.md): stock has no separate current-value
 * routine; ui_translate_setting_value's default case reads the profile value
 * itself and the other cases inline their own reads. The located
 * SETTINGS_TRANSLATE layout names the phases and, over the switch range, the
 * settings that take the default case and those whose display path has no
 * side effects and ignores the row key. */
#include "x70mod.h"
#include "x70mod_target.h"
#include "x70_mod_settings.h"
#include "fm_settings_gates.h"

#if X70MOD_SETTINGS_TRANSLATE_FORM == 1

#define WORDS(prefix) { \
    prefix##_0, prefix##_1, prefix##_2, prefix##_3, prefix##_4, prefix##_5, prefix##_6, prefix##_7, \
    prefix##_8, prefix##_9, prefix##_10, prefix##_11, prefix##_12, prefix##_13, prefix##_14, prefix##_15, \
    prefix##_16, prefix##_17, prefix##_18, prefix##_19, prefix##_20, prefix##_21, prefix##_22, prefix##_23, \
    prefix##_24, prefix##_25, prefix##_26, prefix##_27, prefix##_28, prefix##_29, prefix##_30, prefix##_31 }

static const unsigned int default_cases[32] = WORDS(X70MOD_SETTINGS_TRANSLATE_DEFAULT_CASES);
static const unsigned int display_pure[32] = WORDS(X70MOD_SETTINGS_TRANSLATE_DISPLAY_PURE);

unsigned int ui_translate_setting_value(int phase, unsigned int menu_key, int setting);

/* Ids outside the switch range take the default case. */
static int case_bit(const unsigned int *bits, unsigned int id, int outside)
{
    unsigned int offset = id - X70MOD_SETTINGS_TRANSLATE_CASE_FIRST;
    if (offset >= X70MOD_SETTINGS_TRANSLATE_CASE_COUNT) return outside;
    return bits[offset >> 5] >> (offset & 31u) & 1u;
}

int fm_settings_choice_attachable(unsigned int id)
{
    return case_bit(default_cases, id, 1);
}

/* A mod id's value for every phase; an extra stock choice only where stock
 * reads it, in the default case, and only while its owner selects a mod key. */
int fm_settings_translate_current(int phase, unsigned int menu_key, int setting, unsigned int *value)
{
    unsigned int id = (unsigned int)setting, key;
    (void)phase;
    (void)menu_key;
    switch (fm_settings_gate_routes(id)) {
    case FM_SETTINGS_ROUTE_MOD:
        *value = x70_mod_setting_current(id);
        return 1;
    case FM_SETTINGS_ROUTE_CHOICE:
        if (!fm_settings_choice_attachable(id)) return 0;
        key = x70_stock_choice_selected(id);
        if (key == X70_MOD_VALUE_NONE) return 0;
        *value = key;
        return 1;
    default:
        return 0;
    }
}

/* What stock draws for the row, where that path is free of side effects and
 * does not read the row key; X70_MOD_VALUE_NONE for the rest. */
unsigned int x70_settings_current_stock(unsigned int id)
{
    if (!case_bit(display_pure, id, X70MOD_SETTINGS_TRANSLATE_DEFAULT_PURE)) return X70_MOD_VALUE_NONE;
    return FM_STOCK(ui_translate_setting_value)(X70MOD_SETTINGS_TRANSLATE_DISPLAY_PHASE, 0, (int)id);
}

#else
/* Entry form: stock reads a row's current value through a separate
 * ui_setting_current_value, whose own gate serves mod ids and extra stock
 * choices for every setting. The translate gate adds nothing here. */
int fm_settings_translate_current(int phase, unsigned int menu_key, int setting, unsigned int *value)
{
    (void)phase;
    (void)menu_key;
    (void)setting;
    (void)value;
    return 0;
}

int fm_settings_choice_attachable(unsigned int id)
{
    (void)id;
    return 1;
}
#endif
