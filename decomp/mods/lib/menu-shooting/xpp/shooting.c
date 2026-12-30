/* lib/menu-shooting on the X-T20 2.11: the REC menu's I.Q. page (IMAGE QUALITY
 * SETTING, RECMENU_IMAGE_TBL), this body's counterpart of the X70 shooting menu.
 *
 * lib/menu's X-T20 engine appends one row per X70_MENU_ITEM declaration that names
 * this list as its parent, after the page's 18 stock rows (page 3 of the list), shows
 * the item's value and opens its choices. The list here is an identity only: no stock
 * node layout is read or written and no stock table word is patched by this library
 * (the engine owns RECMENU_IMAGE_TBL's row and resource words). lib/menu/xpp/README.md. */
#include "x70_menu.h"

struct xpp_menu_list ui_shooting_menu_node = { XPP_MENU_SETUP_IMAGE };
