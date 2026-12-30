/* Which top-level menus apply in the EXR II stock mode. */
#include "fm_stock_menu_exr2.h"

int FM_StockMenu_topHidden(FM_StockMenuPlace place)
{
    unsigned int mode = FM_STOCK_MENU_EXR2_MODE();
    int playback = mode == FM_STOCK_MENU_MODE_PLAY || mode == FM_STOCK_MENU_MODE_SETUP_PLAY;
    switch (place) {
    case FM_STOCK_MENU_PLACE_PLAYBACK:
        return !playback;
    case FM_STOCK_MENU_PLACE_SHOOTING:
        return playback;
    default:
        return 0; /* SET-UP applies in every mode. */
    }
}
