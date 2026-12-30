/* lib/menu on the X-Processor Pro 2.11: an X70_MENU_ITEM's value, for lib/resources'
 * X-T20 settings registry (resources/settings "xpp"). README.md ("Settings identity").
 *
 * An item's settings id is X70_MOD_SETTING_FIRST (0x7000) + its index among the card's
 * items in key order (x70_menu_item_setting, declared in x70_menu_xpp.h); ids below
 * 0x7000 + XPP_MENU_ENTRIES are items. Before the engine builds its tables, at the
 * first menu-table lookup of the boot, no item has an id. */
#ifndef XPP_MENU_SETTINGS_H
#define XPP_MENU_SETTINGS_H

#include "xpp_menu_entries.h"

/* The item a settings id names, or 0. */
const struct xpp_menu_item *xpp_menu_item_of_setting(unsigned int id);
/* The item's current value as a choice index (0 when the item is not on the card). While
 * its chooser or popup is open this is the cursor's choice: this body applies a choice on
 * every cursor move, and DISP/BACK restores the value the chooser opened with. */
unsigned int xpp_menu_item_current(const struct xpp_menu_item *item);
/* 1 and *index = the item's current choice index while its Fn chooser, Q popup or SET-UP
 * option popup is the open table, else 0 (index unchanged). */
int xpp_menu_item_staged(const struct xpp_menu_item *item, unsigned int *index);
/* Store choice `index` as a choice from the menu would (.changed, the save request of
 * .file; a catalog's allowed/apply). On the `ui` task only, in REC, PLAY or set-up. */
void xpp_menu_item_apply(const struct xpp_menu_item *item, unsigned int index);

#endif
