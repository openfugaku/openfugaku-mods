/* resources/settings on the X-Processor Pro 2.11: the mod settings registry without
 * stock hooks (README.md).
 *
 * This body has none of the X70 settings gates that settings_hooks.S installs: the
 * X-T20 menu's value, availability and apply paths are lib/menu's (lib/menu/xpp), which
 * owns those stock entries. This object therefore keeps only the registry that shared
 * libraries call:
 *
 * - an X70_MENU_ITEM is a setting through lib/menu's settings identity
 *   (xpp_menu_settings.h): its id is x70_menu_item_setting(item), and its current and
 *   previewed values are the item's choice index;
 * - x70_mod_setting_register() records a declaration and gives it an id from
 *   0x7000 + XPP_MENU_ENTRIES on, past every item id. A registration gets no native
 *   row, chooser or Q tile here; its current value is the declaration's current();
 * - x70_stock_choice_changed() does nothing unless the card links lib/menu-stock-choices,
 *   whose strong definition replaces this weak one; on X70 too, a setting that is not an
 *   enrolled stock choice changes nothing.
 *
 * Every other function of x70_mod_settings.h is not defined here, so a mod that needs
 * one fails to link and the builder reports the name. No stock code is called and
 * nothing is written outside this object's own RAM. */
#include "x70mod.h"
#include "../../include/x70_mod_settings.h"
#include "x70_menu.h"
#include "xpp_menu_settings.h"
#include "x70_stock_choices.h"

static X70_SHARED struct x70_mod_setting_state *registered;
X70_SHARED unsigned int x70_mod_settings_status, x70_mod_settings_count;

/* Item ids are 0x7000 .. 0x7000 + XPP_MENU_ENTRIES - 1 (lib/menu/xpp/README.md). */
#define FIRST_REGISTERED (X70_MOD_SETTING_FIRST + XPP_MENU_ENTRIES)

static int reject(unsigned int status)
{
    x70_mod_settings_status |= status;
    return -1;
}

/* The X70 registry's declaration rule, kept so a declaration accepted there is accepted
 * here. The stock-transaction owners name no stock code on this body. */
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
    struct x70_mod_setting_state *state;
    if (id < FIRST_REGISTERED || id >= X70_MOD_SETTING_LIMIT) return 0;
    for (state = registered; state; state = state->next)
        if (state->id == id) return state;
    return 0;
}

int x70_mod_setting_is_registered(unsigned int id)
{
    return find(id) != 0 || xpp_menu_item_of_setting(id) != 0;
}

/* A registration's owner first, then an X70_MENU_ITEM: lib/menu compares the pointer
 * with its items and never reads through it, so any owner pointer is safe to pass. */
unsigned int x70_mod_setting_id_for_owner(const void *owner)
{
    struct x70_mod_setting_state *state;
    if (!owner) return 0;
    for (state = registered; state; state = state->next)
        if (state->owner == owner) return state->id;
    return x70_menu_item_setting((const struct xpp_menu_item *)owner);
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
        for (id = FIRST_REGISTERED; id < X70_MOD_SETTING_LIMIT && find(id); ++id) {}
        if (id == X70_MOD_SETTING_LIMIT) return reject(X70_MOD_SETTING_IDS_EXHAUSTED);
    } else if (id < FIRST_REGISTERED || id >= X70_MOD_SETTING_LIMIT) {
        /* An id in the item range would name an X70_MENU_ITEM once lib/menu builds. */
        return reject(X70_MOD_SETTING_BAD_DECLARATION);
    }
    if (find(id)) return reject(X70_MOD_SETTING_DUPLICATE);
    state->setting = setting;
    state->owner = owner;
    state->id = id;
    state->staged = state->previewing = state->previous = 0;
    state->next = registered;
    registered = state;
    ++x70_mod_settings_count;
    return 0;
}

/* An item's choice index; a registration's committed key (it has no popup to stage);
 * X70_MOD_VALUE_NONE for an id nothing owns, as on X70. */
unsigned int x70_mod_setting_current(unsigned int id)
{
    const struct xpp_menu_item *item = xpp_menu_item_of_setting(id);
    struct x70_mod_setting_state *state;
    if (item) return xpp_menu_item_current(item);
    state = find(id);
    if (!state) return X70_MOD_VALUE_NONE;
    return state->setting->current(state->setting->context);
}

/* 1 and *key = the item's choice index while its Fn chooser, Q popup or SET-UP option
 * popup is open. This body applies a choice on every cursor move, so the index is also
 * its current value (lib/menu/xpp/README.md, "Settings identity"). A registration has
 * no popup here, so it never previews. */
int x70_mod_setting_preview(unsigned int id, unsigned int *key)
{
    const struct xpp_menu_item *item = xpp_menu_item_of_setting(id);
    if (!item || !key) return 0;
    return xpp_menu_item_staged(item, key);
}

/* Weak: lib/menu-stock-choices defines the enrolled version when a card links it. */
__attribute__((weak)) void x70_stock_choice_changed(unsigned int setting)
{
    (void)setting;
}
