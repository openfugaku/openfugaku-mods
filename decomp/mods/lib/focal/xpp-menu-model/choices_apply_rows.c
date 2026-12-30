/* focal/xpp-menu-model's choice apply on the X-Processor 4 bodies with the stock settings
 * service (lib/stock-settings/xp4: the X-T3, X-E4 and X-S10): a value goes through the service's rows
 * apply, as stock's menu applies it. The lib.json "xpp" "target_sources" wiring builds this file
 * there and choices_apply_setparam.c on the other bodies. */
#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"
#include "fm_stock_settings_xp4.h"
#include "choices_apply.h"

#define UI_MODE_REC 3u

extern volatile unsigned char ui_mode;
/* Stock's menu session flag (byte getter 0xf223e8, set while the stock menu node is up). The apply
 * and dependency code of several settings (AF MODE's ALL flag, the menu-open bit it hands to the
 * shooting task) branches on it, so the page raises it for the length of one apply; bodies whose
 * target names no such flag apply as before. */
extern volatile unsigned char menu_open __attribute__((weak));
/* The stock menu's setp_apply_row hook, which runs a mod's apply() for its extra key and clears
 * the mod's key for a stock one; the Focal page is not the stock menu, so it asks directly. */
extern int xpp_menu_stock_apply(unsigned int *args) __attribute__((weak));
extern void xpp_menu_stock_forwarded(unsigned int property, unsigned int key) __attribute__((weak));

static int apply_choice(const struct Focalized_XppChoices *choices, unsigned int index,
                        unsigned int *group_held)
{
    const struct Focalized_XppChoice *choice;
    unsigned int liked;
    if (index >= choices->count) return 0;
    choice = &choices->choice[index];
    /* A mod's row is applied by the mod's handler, not the stock setparam path. */
    if (choices->mod) return choice->allowed && xpp_menu_property_choose(choices->property, choice->key);
    liked = like_key(choice->property, choice->key);
    if (ui_mode != UI_MODE_REC || !choice->allowed) return 0;
    if (choice->availability == FOCALIZED_XPP_AVAILABILITY_STOCK_TABLE &&
        !avail_is_allowed(input_record_mode, choice->property, liked))
        return 0;
    if (choice->availability == FOCALIZED_XPP_AVAILABILITY_STOCK_TABLE && choice->parent_key &&
        !avail_is_allowed(input_record_mode, choices->property, choice->parent_key))
        return 0;
    if (choice->availability == FOCALIZED_XPP_AVAILABILITY_UNGATED &&
        (menucom_request(choice->property, liked) == MENUCOM_DISABLED ||
         (choice->parent_key && menucom_request(choices->property, choice->parent_key) == MENUCOM_DISABLED)))
        return 0;
    struct FM_SettingRef ref;
    if (!choice->parent_key && liked == choice->key && FM_StockSettingsXp4ApplyRef(choice->property, &ref)) {
        struct FM_StockSettings *settings = FM_StockSettingsBody();
        struct FM_SettingRead current;
        if (FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &current) != FM_SETTING_READ_OK)
            return 0;
        struct FM_SettingSelection selection = {choice->key, current.revision};
        struct FM_SettingRequest request = FM_StockSettingsApply(settings, ref, selection);
        struct FM_SettingOutcome outcome;
        return request.admission == FM_SETTING_ACCEPTED &&
            FM_StockSettingsOutcome(settings, request.token, &outcome) && outcome.completion == FM_SETTING_COMMITTED;
    }
    const struct FM_Xp4SettingRows rows = {
        .property = choice->property, .key = choice->key, .native_key = liked,
        .parent_property = choices->property, .parent_key = choice->parent_key,
        .button = choices->slot, .grouped = choice->parent_key != 0,
        .group_held = group_held,
        .apply_extension = xpp_menu_stock_apply, .read = Focalized_xppSettingGet,
        .apply_forwarded = xpp_menu_stock_forwarded,
        .shown_table = choices->table, .shown_key = choices->table ? Focalized_xppListedKey : 0,
    };
    struct FM_Xp4SettingResult result = FM_StockSettingsXp4ApplyRows(&rows);
    return result.completion == FM_SETTING_COMMITTED || result.extension_owns_result;
}

/* Stock applies a picked value inside its menu session (menu_open is 1 from the menu's first
 * frame); the Focal page is up without that session, so the session flag is held for the apply.
 *
 * A row of a shared slot property applies with stock's open-row byte naming the row's button, as
 * stock's own list leaves it; a refused apply puts the byte back. slot_byte is 0 on a body that does
 * not locate the byte (the weak symbol would sit at address 0, which faults once the firmware has
 * moved its exception vectors), and for every row with no button slot. */
int Focalized_xppMenuApplyChoice(const struct Focalized_XppChoices *choices, unsigned int index)
{
    return Focalized_xppMenuApplyGroupChoice(choices, index, 0);
}

int Focalized_xppMenuApplyGroupChoice(const struct Focalized_XppChoices *choices,
                                      unsigned int index, unsigned int *group_held)
{
    unsigned char was;
    int applied;
    was = choices->slot_byte ? *choices->slot_byte : 0;
    if (choices->slot_byte) *choices->slot_byte = choices->slot_button;
    if (choices->mod) {
        unsigned char was_open = menu_open;
        menu_open = 1;
        applied = apply_choice(choices, index, group_held);
        menu_open = was_open;
    } else {
        applied = apply_choice(choices, index, group_held);
    }
    if (!applied && choices->slot_byte) *choices->slot_byte = was;
    return applied;
}

