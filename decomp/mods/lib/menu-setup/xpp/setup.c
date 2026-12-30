/* lib/menu-setup on the X-T20 2.11: the SET-UP tab's section list (SETUP_TBL: USER
 * SETTING .. CONNECTION SETTING), this body's counterpart of the X70 SETUP root.
 *
 * lib/menu's X-T20 engine appends one row per X70_MENU_ITEM declaration that names
 * this list as its parent, after the seven stock section rows, shows the item's value
 * and opens its choices. The list here is an identity only: no stock node layout is
 * read or written and no stock table word is patched by this library (the engine owns
 * SETUP_TBL's row and resource words). lib/menu/xpp/README.md. */
#include "x70_menu.h"

struct xpp_menu_list ui_setup_menu_node = { XPP_MENU_SETUP_ROOT };
