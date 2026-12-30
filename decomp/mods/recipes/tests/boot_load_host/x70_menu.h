/* What card.c takes from lib/menu's headers. */
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
int x70_menu_post(void (*work)(void));
