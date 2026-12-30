/* Extra rows at the ends of Focalized UI's SET-UP pages. Their stock records
 * stay under their original owners. */
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_stock_menu_native.h"
#include "fm_mod_menu.h"
#include "fm_stock_menu_native.h"
#include "menu_tabs.h"
#include "MenuStack.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"

extern const struct x70_menu_item fm_features_shooting_row;

/* The SHOW/HIDE page already owns stock's computed feature records. Link
 * through its native opener so both styles keep the same page and actions. */
static FM_MenuId Focalized_featuresOpener(void)
{
    static uint32_t revision;
    static FM_MenuId opener = FM_MENU_NONE;
    static int known;
    const uint32_t current = FM_Menu_revision();
    if (!known || revision != current) {
        const struct x70_menu_node *page = x70_menu_item_node(fm_features_shooting_row.parent_item);
        const unsigned int rows = x70_menu_node_raw_count(page);
        if (!rows) return FM_MENU_NONE;
        revision = current;
        known = 1;
        opener = FM_MENU_NONE;
        for (unsigned int raw = 0; raw < rows; ++raw) {
            if (x70_menu_row_item(page, raw) != &fm_features_shooting_row) continue;
            opener = FM_StockMenu_rowId(page, raw);
            break;
        }
    }
    return opener;
}

int Focalized_featuresLinkCount(uint32_t parent)
{
    (void)parent;
    return Focalized_featuresOpener() != FM_MENU_NONE;
}

void Focalized_featuresLinkNode(uint32_t item, struct FM_MenuNode *out)
{
    (void)item;
    out->kind = FM_MenuKind_LINK;
    out->target = Focalized_featuresOpener();
    if (out->target == FM_MENU_NONE) out->status = FM_MenuStatus_HIDDEN;
}

FM_MENU(focalized_button_dial_extras,
    PAGE("BUTTON/DIAL SETTING",
        LINK(ae_af_scene.ae_af_lock_mode, OPTIONAL),
        LINK(ae_af_lock_mode, STATUS(Focalized_stockLockModeStatus)),
        LINK(ae_af_scene.ae_af_lock_button, OPTIONAL, LABEL(MenuOrder_lockButtonArrangementLabel)),
        LINK(ae_af_lock_button, STATUS(Focalized_stockLockButtonStatus)),
        LINK(control_ring_setting)), INTERFACE);

FM_MENU(focalized_screen_extras,
    PAGE("SCREEN SET-UP",
        LINK(hud_layout, OPTIONAL),
        ROWS(Focalized_featuresLinkCount, Focalized_featuresLinkNode)), INTERFACE);

FM_MENU(focalized_save_data_extras,
    PAGE("SAVE DATA SET-UP",
        LINK(recipe_exif, OPTIONAL)), INTERFACE);

FM_MenuId Focalized_extraRows(FM_MenuId page)
{
    if (page == FM_Menu_placeId(FM_STOCK_MENU_PLACE_BUTTON_DIAL)) return FM_MENU_focalized_button_dial_extras;
    if (page == FM_Menu_placeId(FM_STOCK_MENU_PLACE_SCREEN_SETUP)) return FM_MENU_focalized_screen_extras;
    if (page == FM_Menu_placeId(FM_STOCK_MENU_PLACE_SAVE_DATA)) return FM_MENU_focalized_save_data_extras;
    return FM_MENU_NONE;
}

int Focalized_extraRow(FM_MenuId row)
{
    const FM_MenuId parent = FM_Menu_getParentId(row);
    return parent == FM_MENU_focalized_button_dial_extras ||
        parent == FM_MENU_focalized_screen_extras || parent == FM_MENU_focalized_save_data_extras;
}

FM_MenuId Focalized_extraRowLink(FM_MenuId page, FM_MenuId target)
{
    if (page == FM_Menu_placeId(FM_STOCK_MENU_PLACE_SCREEN_SETUP) && target == Focalized_featuresOpener())
        return FM_ModMenu_computedRow(FM_MENU_focalized_screen_extras__rows, 0);
    return FM_ModMenu_linkTo(Focalized_extraRows(page), target);
}
