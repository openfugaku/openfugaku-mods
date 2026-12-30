/* The X-Pro2 draws the Q grid directly through the icon getters. The Q
 * film list's first row is PROVIA. Keep its stock ID and dimensions and
 * substitute just the vector payload while the extra choice is active. */
#include "film_body_xt20.h"
#include "fm_hook.h"
#include "xpp_menu_stock.h"

extern const struct xpp_stock_record quickmenu_fsim_resources[];
extern const unsigned char film_classic_neg_q_gvff[];
extern volatile unsigned char ui_mode, menu_open;
extern char menu_node[];

int FM_Film_quickIconData(unsigned int *args)
{
    if (args[0] != quickmenu_fsim_resources[0].word[XPP_FILM_QUICK_TILE_WORD] ||
        ui_mode != 3 || !menu_open ||
        *(volatile unsigned int *)(menu_node + 4) != XPP_MENU_QUICK_SCREEN_ID ||
        xpp_menu_effective_key(FILM_BODY_PROPERTY) != FILM_BODY_FIRST)
        return 0;
    args[0] = (unsigned int)film_classic_neg_q_gvff;
    return 1;
}
FM_HOOK_ENTRY_ARGS(icon_data, FM_Film_quickIconData);
