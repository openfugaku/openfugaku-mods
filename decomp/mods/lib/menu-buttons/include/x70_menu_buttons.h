#ifndef X70_MENU_BUTTONS_H
#define X70_MENU_BUTTONS_H

#include "menu_buttons_target.h"
#define X70_BUTTON_MENU_FIRST_KEY FUJIMOD_BUTTON_MENU_FIRST_KEY

#if X70_MENU_NODE_BYTES == 0x24
extern struct x70_menu_node ui_button_dial_menu_node;
#define X70_BUTTON_MENU_PARENT (&ui_button_dial_menu_node)
#else
#define X70_BUTTON_MENU_PARENT ((struct x70_menu_node *)FUJIMOD_BUTTON_MENU_NODE)
#endif

#endif
