/* Host stand-in for lib/menu: a page that is always presented and open. */
#ifndef TEXT_ENTRY_SESSION_X70_MENU_H
#define TEXT_ENTRY_SESSION_X70_MENU_H
struct session_menu_cursor { int active_1368; };
extern struct session_menu_cursor menu_cursor;
int x70_menu_page_presenting(void);
const void *x70_menu_page_opener(void);
void x70_menu_redraw(void);
#endif
