/* What focus_bkt.c takes from lib/menu. A posted function runs on the next UI pass. */
#ifndef HOST_X70_MENU_H
#define HOST_X70_MENU_H
int x70_menu_post(void (*work)(void));
void x70_menu_redraw(void);
int x70_menu_rec_without_active_menu(void);
int x70_menu_presenter_open(void);
#endif
