#ifndef FM_STOCK_MENU_PAGES_H
#define FM_STOCK_MENU_PAGES_H

/* How stock presents its own pages, where a body's catalog can say it: which
 * of stock's tabs a menu's row is, the title stock writes above a page, and
 * how many rows stock shows on one screen of a page (its title's "1/4"
 * counts such screens).
 *
 * Reads answer 1 when the body says, 0 when it does not (another body, a row
 * that is no tab, an id that names nothing), -1 for a null argument. UI
 * task. Nothing here is a copy of stock's tables. */

#include "fm_stock_menu.h"

/* Stock's tabs, by what they are; the same number on every body. A body's
 * movie menu has tabs of its own (AUDIO, TIME CODE), the playback menu one. */
enum FM_StockMenuTab {
    FM_STOCK_MENU_TAB_NONE = 0,
    FM_STOCK_MENU_TAB_IMAGE_QUALITY,    /* I.Q.: IMAGE QUALITY SETTING */
    FM_STOCK_MENU_TAB_AF_MF,            /* AF/MF SETTING */
    FM_STOCK_MENU_TAB_SHOOTING,         /* SHOOTING SETTING (the camera) */
    FM_STOCK_MENU_TAB_FLASH,            /* FLASH SETTING */
    FM_STOCK_MENU_TAB_MOVIE,            /* MOVIE SETTING */
    FM_STOCK_MENU_TAB_AUDIO,            /* AUDIO SETTING (movie menu) */
    FM_STOCK_MENU_TAB_TIME_CODE,        /* TIME CODE SETTING (movie menu) */
    FM_STOCK_MENU_TAB_SETUP,            /* SET UP (the wrench) */
    FM_STOCK_MENU_TAB_NETWORK,          /* NETWORK/USB SETTING */
    FM_STOCK_MENU_TAB_MY_MENU,          /* MY MENU */
    FM_STOCK_MENU_TAB_PLAYBACK,         /* PLAY BACK MENU */
    FM_STOCK_MENU_TABS
};

/* The tab row `row` of a menu (a row of a page FM_StockMenu_root answers)
 * is. 0 for any other row, or a tab the body does not name. */
int FM_StockMenu_tab(FM_StockMenuRow row, enum FM_StockMenuTab *tab);

/* The title stock writes above `page` when it is open: stock's own text,
 * which can differ from the row that opens it (SET UP's SOUND SET-UP row
 * opens a page titled SOUND SETTING). 0 when stock keeps none. */
int FM_StockMenu_pageTitle(FM_StockMenuPage page, FM_StockResource *title);

/* The rows stock shows on one screen of `page`. */
int FM_StockMenu_pageRows(FM_StockMenuPage page, unsigned int *rows);

#endif
