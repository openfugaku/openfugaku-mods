/* What movie_film.c asks of lib/menu. */
#ifndef X70_MENU_H
#define X70_MENU_H

struct x70_menu_item { int unused; };
int x70_menu_post(void (*callback)(void));
void x70_menu_refresh(void);
int x70_menu_refresh_choices(const struct x70_menu_item *item);
int x70_menu_redraw_after_choice_close(const struct x70_menu_item *item);

#endif
