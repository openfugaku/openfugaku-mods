/* lib/menu-save-data on the X-T20 2.11: SET UP > SAVE DATA SET-UP.
 *
 * The page is stock SETUP_SAVE_TBL; lib/menu's X-T20 engine (lib/menu/xpp)
 * appends one row per X70_MENU_ITEM declaration that names this list as its parent,
 * shows the item's value and opens its choices. The list here is an identity only:
 * no stock node layout is read or written and no stock table word is patched by this
 * library (the engine owns SETUP_SAVE_TBL's row and resource words). */
#include "x70_menu_save_data.h"

struct xpp_menu_list ui_save_data_menu_node = { XPP_MENU_SETUP_SAVE_DATA };
