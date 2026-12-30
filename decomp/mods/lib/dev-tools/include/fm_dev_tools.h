#ifndef FM_DEV_TOOLS_H
#define FM_DEV_TOOLS_H

/* The DEVTOOLS page of the SET UP menu (dev_tools.c). A row goes on it by
 * naming the page as its parent.
 *
 * Where menus are declared (fm_menu_declare.h) the page is the menu
 * `dev_tools`: FM_MENU_ATTACH(row, IN(dev_tools), ORDER(n)). The Cortex-A7
 * card builds write native menu records instead, and there the page is the
 * record below: `.parent_item = &dev_tools_item, .key = n`. */
#ifdef A7_CARD_TARGET
#include "x70_menu.h"

extern const struct x70_menu_item dev_tools_item;
#endif

#endif
