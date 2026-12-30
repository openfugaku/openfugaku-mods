/* The X-T3's MY MENU in the X100VI look: lib/my-menu's page and MyMenuViews.c's pages, where stock
 * lists its MY MENU tab (lib/menu-provider-stock/xp4 lists the interface's page there; stock's own
 * MY MENU page stays readable through the provider, and SET UP's MY MENU SETTING rows still hand off
 * to stock's menu). Its rows are named for MYMENU.JSN by the provider's identity.c.
 *
 * The pin buttons are the X-T3's AE-L and AF-L (input_my_menu_xt3_511.c); AE-L pins by default. */
#include "my_menu_views.h"
#include "input_profile.h"
#include "fm_mod_menu.h"
#include "fm_stock_menu.h"
#include "fm_menu_declarations.h"

static const struct Focalized_MyMenuControl xt3_my_menu_controls[] = {
    {"ae_lock_button", "AE-L", FOCALIZED_KEY_AE_LOCK},
    {"af_lock_button", "AF-L", FOCALIZED_KEY_AF_LOCK},
};

const char *FM_MyMenu_defaultPinShortcut(void) { return xt3_my_menu_controls[0].name; }

const struct Focalized_MyMenuBody *Focalized_sessionMyMenuBody(void)
{
    static const struct Focalized_MyMenuBody body = {
        .controls = xt3_my_menu_controls,
        .control_count = sizeof xt3_my_menu_controls / sizeof xt3_my_menu_controls[0],
        .show_pin_control_in_feedback = true,
        .icon = Focalized_myMenuProfileGlyph,
    };
    return &body;
}

const struct FM_ModMenuRootPage *FM_ModMenu_rootPages(unsigned int *count)
{
    static const struct FM_ModMenuRootPage pages[] = {
        {FM_MENU_my_menu, FM_STOCK_MENU_PLACE_MY_MENU, FM_STOCK_MENU_PLACE_COUNT},
    };
    *count = sizeof pages / sizeof pages[0];
    return pages;
}
