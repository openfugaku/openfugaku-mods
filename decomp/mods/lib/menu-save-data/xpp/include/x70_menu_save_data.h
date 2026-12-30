/* lib/menu-save-data on the X-Processor Pro 2.11: SET UP > SAVE DATA SET-UP.
 *
 * The page is stock SETUP_SAVE_TBL; lib/menu's X-T20 engine (lib/menu/xpp)
 * appends one row per X70_MENU_ITEM declaration that names this list as its parent,
 * shows the item's value and opens its choices. The list is an identity only: no
 * stock node layout is read, and the declarations' keys (which start above every
 * stock key, as on X70) order their rows. This body's x70_menu_save_data.h, selected
 * by lib/menu-save-data/lib.json's xpp "include". lib/menu/xpp/README.md. */
#ifndef X70_MENU_SAVE_DATA_H
#define X70_MENU_SAVE_DATA_H

#include "x70_menu.h"

extern struct xpp_menu_list ui_save_data_menu_node;
#define FUJIMOD_SAVE_DATA_MENU_FIRST_KEY 0x8000
#define X70_SAVE_DATA_MENU_KEY(n) (FUJIMOD_SAVE_DATA_MENU_FIRST_KEY + (n))

#endif
