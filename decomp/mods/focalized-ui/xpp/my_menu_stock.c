#include "../my_menu_views.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include "fm_xpp_menu_rows.h"
#include "xpp_focal_menu.h"
#include "focal_list_page.h"
#include <string.h>

/* The input-profile port supplies these app keys. Zero keeps each setting
 * readable and selectable before the corresponding key arrives. */
#ifdef XPP_KEY_AF_LOCK
#include "../input_profile.h"
#define MY_MENU_KEY(name) FOCALIZED_KEY_##name
#else
#define MY_MENU_KEY(name) 0
#endif
static const struct Focalized_MyMenuControl controls[] = {
    {"af_lock_button", "AF-L", MY_MENU_KEY(AF_LOCK)},
    {"ae_lock_button", "AE-L", MY_MENU_KEY(AE_LOCK)},
    {"fn1_button", "Fn", MY_MENU_KEY(FN1)},
};

static const char *category(FM_MenuId page, unsigned int *glyph)
{
    static const char *const labels[] = {"I.Q.", "AF/MF", "SHOOT", "FLASH", "MOVIE", "SET UP"};
    const int tab = FM_XppMenu_pageIndex(page);
    if (tab < 0 || (unsigned int)tab >= sizeof labels / sizeof labels[0]) return NULL;
    char title[FOCAL_TEXT_BYTES];
    if (FM_XppMenu_tabTitle((unsigned int)tab, title, sizeof title))
        *glyph = FM_XppStock_captionGlyph(title);
    return labels[tab];
}

/* OPEN MENU TO: every tab of the rail, by its rail index. */
static const struct Focalized_MyMenuControl open_targets[] = {
    {"image_quality", "IMAGE QUALITY", 0},
    {"af_mf", "AF/MF", 1},
    {"shooting", "SHOOTING", 2},
    {"flash", "FLASH", 3},
    {"movie", "MOVIE", 4},
    {"set_up", "SET UP", 5},
    {"my_menu", "MY MENU", XPP_FOCAL_MENU_MY_TAB},
};

const struct Focalized_MyMenuBody *Focalized_sessionMyMenuBody(void)
{
    static const struct Focalized_MyMenuBody body = {
        .controls = controls, .icon = Focalized_myMenuProfileGlyph, .category = category,
        .control_count = sizeof controls / sizeof controls[0],
        .open_targets = open_targets, .open_target_count = sizeof open_targets / sizeof open_targets[0],
    };
    return &body;
}
