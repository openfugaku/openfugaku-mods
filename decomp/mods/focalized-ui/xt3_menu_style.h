#ifndef FOCALIZED_XT3_MENU_STYLE_H
#define FOCALIZED_XT3_MENU_STYLE_H
/* MENU STYLE: STOCK draws the menu with xt3_menu_screen.c in the stock X-T3 menu's layout; X100VI
 * with the shared menu stack over the stock menu tree (xt3_menu_tree.c). */
enum { FOCALIZED_XT3_STYLE_STOCK, FOCALIZED_XT3_STYLE_X100VI, FOCALIZED_XT3_STYLES };
/* The look the menu opens in before the card's settings are read, and when they name none: X100VI on a
 * target whose stock menus lib/menu-provider-stock/xp4 provides as a menu tree
 * (FM_XPP_NATIVE_FOCAL_MENU), STOCK on one without. */
#ifdef FM_XPP_NATIVE_FOCAL_MENU
#define FOCALIZED_XT3_STYLE_DEFAULT FOCALIZED_XT3_STYLE_X100VI
#else
#define FOCALIZED_XT3_STYLE_DEFAULT FOCALIZED_XT3_STYLE_STOCK
#endif
/* How many of them the body draws, from STOCK on: a body without the menu tree draws STOCK alone
 * (xt3_tree_none.c). */
int Focalized_xt3StyleCount(void);
/* The menu style saved on the SD card; STOCK when the body does not draw the saved one. */
int Focalized_xt3StyleGet(void);
void Focalized_xt3StyleSet(int style);
/* A style's MENU STYLE caption. */
const char *Focalized_xt3StyleLabel(int style);
#endif
