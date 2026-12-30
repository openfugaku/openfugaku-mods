/* The keyboard's host on the lib/menu bodies: a lib/menu page (presented over
 * stock's shooting display or stock's menu) or a menu-tree page (Focalized
 * UI's FUJIMOD SET-UP). */
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_menu.h"
#include "fm_text_entry_host.h"

int FM_TextEntryHost_presenting(void)
{
    return x70_menu_page_presenting() || FM_Menu_presenting();
}

void FM_TextEntryHost_redraw(void) { x70_menu_redraw(); }

int FM_TextEntryHost_canOpenStock(void) { return x70_menu_page_opener() != 0; }
