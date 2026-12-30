/* The X-T3's stock list resync for xpp_menu_stock_resync: after the engine rebuilt the open
 * value list's rows in place, run the menu event stock itself sends when a list's rows change
 * (menu_node_refresh with event 0x1b, from the film list rebuild at 0x1b5ef78). It recounts
 * the rows, rebuilds the enabled-row array, moves the cursor to the row menu_shown_value
 * reports (the staged row) and clamps the scroll top, then snapshots the node for uilib. */
#include "x70mod.h"

extern char menu_node[];
extern void menu_node_refresh(unsigned int event, unsigned int key, unsigned int arg2, unsigned int arg3);

enum { MENU_EVENT_REFRESH = 0x1b };

void xpp_menu_stock_resync(void)
{
    unsigned short *table = *(unsigned short *volatile *)menu_node;
    if (table) menu_node_refresh(MENU_EVENT_REFRESH, *table, 0, 0);
}
