/* lib/menu-stock-choices on the X-Processor Pro: X70_STOCK_CHOICE enrollment and its SD card
 * persistence (README.md).
 *
 * A stock choice adds mod keys to a stock setting's lists. stock_rows.c serves the rows through
 * lib/menu's X-T20 engine; this file keeps the registry and the stored names:
 *
 * - x70_stock_choice_enroll() records a declaration with the X70 checks (bad declarations,
 *   duplicate settings and names, capacity) and the same x70_mod_settings_status bits. It also
 *   refuses a choice without an XPP_MENU_STOCK_ROWS declaration for the same setting and keys
 *   (xpp_menu_stock_status bit XPP_MENU_STOCK_NO_ROWS);
 * - x70_stock_choice_changed(setting) records the choice's remembered key by its stable value
 *   name and requests the save of the "stock_choices" section of FUJIMOD/SETTINGS.JSN, in the
 *   X70 schema;
 * - at start the section is read and each stored value is applied with the engine's stock
 *   writes suppressed (xpp_menu_stock_suppress): booting with the card writes no stock setting.
 *   A choice whose stock value underneath was changed without the card therefore stays hidden,
 *   as its current() checks the stock value.
 *
 * The section's stored form belongs to the body: stock_choice_storage.h is implemented by the
 * source the body selects. A body with the X-T20's custom-profile copy also keeps the c1..c7
 * snapshots there (xt20-211/stock_choice_storage.c); the other bodies keep the current values
 * alone (current/stock_choice_storage.c) and ignore a card's snapshot keys.
 *
 * The stock setting only ever holds stock values; nothing here writes camera persistent state. */
#include "xpp_settings.h"
#include "fm_event.h"
#include <string.h>
#include "../resources/include/x70_mod_settings.h"
#include "x70_stock_choices.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "x70mod.h"
#include "xpp_menu_stock.h"
#include "stock_choice_storage.h"

/* stock_rows.c: nonzero suspends x70_settings_apply_stock's stock write. */
extern void xpp_menu_stock_suppress(int begin);
extern const struct xpp_menu_stock_rows *xpp_menu_stock_rows_of(unsigned int setting);
extern unsigned int x70_mod_settings_status;

X70_SHARED const struct x70_persistent_stock_choice *x70_stock_choices[XPP_STOCK_CHOICES];
X70_SHARED unsigned int x70_stock_choices_count, x70_stock_choices_restored;
extern struct x70_settings_file x70_stock_choice_settings;

static int reject(unsigned int status)
{
    x70_mod_settings_status |= status;
    return -1;
}

int x70_stock_choice_enroll(const struct x70_persistent_stock_choice *choice)
{
    const struct xpp_menu_stock_rows *rows;
    unsigned int i, j;
    if (!choice || !choice->setting || choice->setting >= X70_MOD_SETTING_FIRST ||
        !choice->key_count || !choice->settings_key || !choice->settings_key[0] ||
        strlen(choice->settings_key) > X70_STOCK_CHOICE_SETTING_MAX || !choice->value_names ||
        choice->first_key + choice->key_count < choice->first_key ||
        !choice->current || !choice->apply || !choice->clear)
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    rows = xpp_menu_stock_rows_of(choice->setting);
    if (!rows || rows->first_key != choice->first_key || rows->key_count != choice->key_count) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_NO_ROWS;
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    }
    for (i = 0; i < choice->key_count; ++i) {
        const char *name = choice->value_names[i];
        if (!name || !name[0] || strlen(name) > X70_STOCK_CHOICE_VALUE_MAX) return reject(X70_MOD_SETTING_BAD_DECLARATION);
        for (j = 0; j < i; ++j)
            if (!strcmp(name, choice->value_names[j])) return reject(X70_MOD_SETTING_DUPLICATE);
    }
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (x70_stock_choices[i] && (x70_stock_choices[i]->setting == choice->setting ||
            !strcmp(x70_stock_choices[i]->settings_key, choice->settings_key)))
            return reject(X70_MOD_SETTING_DUPLICATE);
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (!x70_stock_choices[i]) {
            x70_stock_choices[i] = choice;
            ++x70_stock_choices_count;
            return 0;
        }
    xpp_menu_stock_status |= XPP_MENU_STOCK_FULL;
    return reject(X70_MOD_SETTING_BAD_DECLARATION);
}

/* The enrolled choice of a stock setting, or null. */
const struct x70_persistent_stock_choice *x70_stock_choice_of(unsigned int setting)
{
    unsigned int i;
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (setting && x70_stock_choices[i] && x70_stock_choices[i]->setting == setting)
            return x70_stock_choices[i];
    return 0;
}

unsigned int x70_stock_choice_remembered(const struct x70_persistent_stock_choice *choice)
{
    return (choice->remembered ? choice->remembered : choice->current)(choice->context);
}

/* This body has no native preview transaction for a stock choice: lib/menu applies a choice on
 * every cursor move and restores it on DISP/BACK, and calls x70_stock_choice_changed only at a
 * committed checkpoint. */
int x70_stock_choice_previewing(unsigned int setting)
{
    (void)setting;
    return 0;
}

static const struct x70_persistent_stock_choice *named(const char *name)
{
    unsigned int i;
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (x70_stock_choices[i] && !strcmp(name, x70_stock_choices[i]->settings_key) &&
            !xpp_menu_stock_rows_of(x70_stock_choices[i]->setting)->binding->session_only)
            return x70_stock_choices[i];
    return 0;
}

unsigned int x70_stock_choice_value_key(const struct x70_persistent_stock_choice *choice, const char *name)
{
    const struct xpp_stock_binding *binding = xpp_menu_stock_rows_of(choice->setting)->binding;
    unsigned int i;
    if (binding->decode_choice) return binding->decode_choice(name);
    for (i = 0; i < choice->key_count; ++i)
        if (!strcmp(name, choice->value_names[i])) return choice->first_key + i;
    return X70_MOD_VALUE_NONE;
}

void x70_stock_choice_changed(unsigned int setting)
{
    const struct x70_persistent_stock_choice *choice = x70_stock_choice_of(setting);
    const char *value = "";
    unsigned int key;
    if (!choice) return;
    const struct xpp_stock_binding *binding = xpp_menu_stock_rows_of(setting)->binding;
    if (binding->session_only) return;
    key = x70_stock_choice_remembered(choice);
    if (key - choice->first_key < choice->key_count) {
        value = binding->encode_choice ? binding->encode_choice(key) :
                choice->value_names[key - choice->first_key];
        if (!value) value = "";
    }
    if (stock_choice_storage_remember(choice->settings_key, value) < 0) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_FILE_FULL;
        return;
    }
    stock_choice_storage_request_save();
}

/* A stored value the enrolled choice cannot name is a rejected document. A binding with its
 * own decoder accepts the values it knows. */
static int stored_value_valid(const char *setting, const char *value)
{
    const struct x70_persistent_stock_choice *choice = named(setting);
    if (choice && value[0] && x70_stock_choice_value_key(choice, value) == X70_MOD_VALUE_NONE &&
        !xpp_menu_stock_rows_of(choice->setting)->binding->decode_choice)
        return -1;
    return 0;
}

/* Validate the whole section, then publish: apply each stored value of an enrolled choice
 * with stock writes suppressed. Unknown settings stay in the file untouched. */
static int decode(const char *text, int length)
{
    int parsed;
    unsigned int i, key;
    parsed = stock_choice_storage_parse(text, length, stored_value_valid);
    if (parsed) return parsed;
    /* The settings layer passes an empty document when the SD card changes.
     * A missing dynamic identity must not survive into the next document. */
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        if (choice && xpp_menu_stock_rows_of(choice->setting)->binding->decode_choice)
            choice->clear(choice->context, X70_MOD_VALUE_NONE);
    }
    for (i = 0; i < stock_choice_storage_count(); ++i) {
        const struct x70_persistent_stock_choice *choice = named(stock_choice_storage_setting(i));
        const char *value = stock_choice_storage_value(i);
        if (!choice || !value[0]) continue;
        key = x70_stock_choice_value_key(choice, value);
        if (key == X70_MOD_VALUE_NONE) continue;
        if (choice->status && choice->status(choice->context, key)) continue;
        xpp_menu_stock_suppress(1);
        choice->apply(choice->context, key);
        xpp_menu_stock_suppress(0);
        ++x70_stock_choices_restored;
    }
    return 1;
}

/* xpp_menu_stock_show made the extra keys first_key + from .. first_key + to - 1 of setting
 * shown: a stored value among them that the choice does not hold yet is applied again, as
 * the start restore applies it (a key whose row was hidden then, such as a film loaded from
 * the card later, may have been refused). */
void xpp_menu_stock_restore_shown(unsigned int setting, unsigned int from, unsigned int to)
{
    const struct x70_persistent_stock_choice *choice = x70_stock_choice_of(setting);
    unsigned int i, key;
    if (!choice || xpp_menu_stock_rows_of(setting)->binding->session_only) return;
    for (i = 0; i < stock_choice_storage_count(); ++i) {
        const char *value = stock_choice_storage_value(i);
        if (strcmp(stock_choice_storage_setting(i), choice->settings_key) || !value[0])
            continue;
        key = x70_stock_choice_value_key(choice, value);
        if (key - choice->first_key < from || key - choice->first_key >= to ||
            choice->current(choice->context) == key)
            continue;
        if (choice->status && choice->status(choice->context, key)) continue;
        xpp_menu_stock_suppress(1);
        choice->apply(choice->context, key);
        xpp_menu_stock_suppress(0);
        ++x70_stock_choices_restored;
    }
}

static int encode(struct x70_json_writer *writer)
{
    return stock_choice_storage_emit(writer);
}

X70_SHARED struct x70_settings_file x70_stock_choice_settings =
    X70_SETTINGS_SECTION("stock_choices", decode, encode, 0, 0, 0);

/* Enrollments run at startup (FM_BootSettings); settings begin once the UI is ready and every
 * choice has enrolled. Where the boot events arrive before lib/xpp-settings' late start (the
 * X-T20), the late start begins them. Where the late start delivers the boot events itself (lib/event's
 * xp4/boot.c on X-Processor 4), its other entries run in name order, this one before the
 * delivery, so no choice has enrolled yet: FM_BootScreenOn, which follows every FM_BootSettings
 * subscriber, begins them instead. */
static X70_SHARED unsigned int section_started;

static void start_section(void)
{
    if (section_started || !x70_stock_choices_count) return;
    section_started = 1;
    x70_settings_start(&x70_stock_choice_settings, 300);
}

static void start(void)
{
    start_section();
}
XPP_LATE_START(start);

static void enrolled_all(void)
{
    if (xpp_settings_started()) start_section();
}
FM_ON(FM_BootScreenOn, enrolled_all);

