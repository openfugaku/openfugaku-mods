#include "../include/fm_stock_action.h"
#include "fm_stock_settings_exr2.h"
#include "fujimod_actions.h"
#include "../include/fm_stock_action_resources.h"
#include "x70_bitmaps.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "fm_stock_action_facts.h"

int FM_StockAction_fnOption(const struct x70_menu_row *row, int index,
                     struct FM_ActionOption *out)
{
    unsigned int key, artwork, resource;
    int raw;
    if (!out || index < 0) return 0;
    key = x70_menu_node_option_key(row->child, (unsigned int)index);
    if (key == ACTION_VALUE_NONE) return 0;
    out->key = key;
    raw = x70_menu_node_option_shown(row->child, key);
    if (raw < 0 || !row->child->records_1c) return 0;
#if FM_STOCK_FN_BUTTON_COUNT
    struct FM_StockSettings *service = FM_StockSettingsBody();
    struct FM_SettingRef ref = {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, row->key + 1, 0};
    struct FM_SettingRead read;
    struct FM_SettingChoice choice;
    out->allowed = false;
    if (service && FM_StockSettingsRead(service, ref, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        FM_StockSettingsChoice(service, ref, read.revision, (size_t)raw, &choice) == FM_SETTING_READ_OK &&
        choice.key == key) out->allowed = choice.availability.allowed;
#else
    out->allowed = FM_StockSettingsExr2_fnAllows(x70_menu_node_setting(row->child), row->key, key);
#endif
    /* The full-page Fn list draws record word 0. Word 1 is the plain
     * caption for a popup and can omit the registered function's icon. */
    resource = (unsigned int)row->child->records_1c[raw].word[0];
    artwork = x70_bitmap_resource(resource) ? resource : FM_StockAction_stockArtwork(resource);
    /* A registered function without a bitmap names none there: its icon is
     * its caption's own, which would otherwise stay in front of the name. */
    if (!artwork) artwork = x70_menu_node_option_artwork(row->child, key);
    x70_menu_node_option_caption(row->child, key, artwork != 0, out->caption.utf8,
                                 sizeof out->caption.utf8);
    out->artwork.kind = !artwork ? FM_IconKind_NONE :
        artwork >= 0xf000u && artwork <= 0xfaffu ? FM_IconKind_GLYPH : FM_IconKind_ARTWORK;
    out->artwork.value = artwork;
    return 1;
}
