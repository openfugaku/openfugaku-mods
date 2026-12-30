#ifndef X70_MENU_BUTTONS_H
#define X70_MENU_BUTTONS_H

/* First appended key after the checked SETUP_BUTTON_TBL prefix. */
#ifdef XPP_CONTROLS_XE3
enum { X70_BUTTON_MENU_FIRST_KEY = 0x105 };
#else
enum { X70_BUTTON_MENU_FIRST_KEY = 0xfd };
#endif
extern struct x70_menu_node ui_button_dial_menu_node;
#define X70_BUTTON_MENU_PARENT (&ui_button_dial_menu_node)

#endif
