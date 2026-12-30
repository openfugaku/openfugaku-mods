/* Pictures of a mod's own for the icon_resource of its menu items, as XPP_MENU_TEXT is for their titles.
 *
 * XPP_MENU_ICON declares one in the format of the stock icons (GVFF, the size in its units);
 * XPP_MENU_ICON_WORD is its number, a link-time constant for the item's declaration. */
#ifndef XPP_MENU_ITEM_ICONS_H
#define XPP_MENU_ITEM_ICONS_H
#include "xpp_icons.h"

#define XPP_MENU_ICON(name, width, height, gvff) XPP_ICON(name, width, height, gvff)
#define XPP_MENU_ICON_WORD(name) XPP_ICON_WORD(name)
#endif
