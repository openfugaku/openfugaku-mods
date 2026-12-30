/* lib/menu while stock's menu is closed: no page is open and none can be closed. */
#include "x70_menu.h"

int x70_menu_close(void) { return -1; }
const struct x70_menu_item *x70_menu_page_opener(void) { return 0; }
const struct x70_menu_item *x70_menu_internal_active_item(void) { return 0; }
void x70_menu_refresh(void) {}
