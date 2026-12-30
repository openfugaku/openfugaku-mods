/* The mod menu tables of a build in which no mod declares a menu. */
#include "fm_mod_menu.h"

const struct FM_ModMenuNode FM_modMenuNodes[] = {{0}};
const uint16_t FM_modMenuNodeCount = 0;
const struct FM_ModMenuAttachment FM_modMenuAttachments[] = {{0}};
const uint16_t FM_modMenuAttachmentCount = 0;
const struct FM_ModMenuText FM_modMenuTexts[] = {{0}};
const uint16_t FM_modMenuTextCount = 0;
const struct FM_ModMenuRows FM_modMenuRows[] = {{0}};
const uint16_t FM_modMenuRowsCount = 0;
const struct FM_ModMenuHooks FM_modMenuHooks[] = {{0}};
const uint16_t FM_modMenuHookCount = 0;
const struct FM_ModMenuViews FM_modMenuViews[] = {{0}};
const uint16_t FM_modMenuViewsCount = 0;
FM_MenuViewFunction *const *const FM_menuViews[] = {0};
const uint16_t FM_menuViewCount = 0;

/* No mod declares a feature, so none hides a row. */
struct x70_menu_item;
int x70_menu_item_shown_by_feature(const struct x70_menu_item *item)
{
    (void)item;
    return 1;
}
