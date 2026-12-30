#ifndef INTERNAL_BACKUP_HOST_X70_MENU_H
#define INTERNAL_BACKUP_HOST_X70_MENU_H

int x70_menu_post(void (*callback)(void));
int xpp_menu_post_pending(void (*callback)(void));
void x70_menu_redraw(void);

#endif
