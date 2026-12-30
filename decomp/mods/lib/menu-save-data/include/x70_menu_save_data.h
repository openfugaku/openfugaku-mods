/* Rows appended to the SAVE DATA SET-UP list. Keys start above every stock key of
 * the selected body. */
#ifndef X70_MENU_SAVE_DATA_H
#define X70_MENU_SAVE_DATA_H
#include "menu_save_data_target.h"
extern struct x70_menu_node ui_save_data_menu_node;
#define X70_SAVE_DATA_MENU_KEY(n) ((int)FUJIMOD_SAVE_DATA_MENU_FIRST_KEY + (n))
#endif
