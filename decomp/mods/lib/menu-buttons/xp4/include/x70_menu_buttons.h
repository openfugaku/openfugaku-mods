/* lib/menu-buttons on the X-Processor 4 bodies (xt4-212, xt3-511): BUTTON/DIAL SETTING as an X70_MENU_ITEM parent (xp4/buttons.c). */
#ifndef X70_MENU_BUTTONS_H
#define X70_MENU_BUTTONS_H

#include "x70_menu.h"

/* Item keys from here order the rows among themselves, after the list's stock rows (SETUP_BUTTON_TBL keys: 0xaa,
 * 0x147..0x163 and 0x1d8 on the X-T4 2.12, 0x9c, 0x121..0x139 and 0x198 on the X-T3 5.11; xp4/buttons.c). */
enum { X70_BUTTON_MENU_FIRST_KEY = 0x1f0 };
extern struct x70_menu_node ui_button_dial_menu_node;
#define X70_BUTTON_MENU_PARENT (&ui_button_dial_menu_node)

#endif
