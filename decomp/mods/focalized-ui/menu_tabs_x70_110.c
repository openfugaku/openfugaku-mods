/* X70 1.10: stock's menus show a tab for each screenful of a top-level
 * menu's rows, each with its own numbered artwork. */
#include "menu_tabs.h"

#include "assets.h"
#include "fm_stock_menu_native.h"
#include "fm_menu_declarations.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include <string.h>

int Focalized_pageTabs(FM_MenuId page, struct Focalized_PageTabs *out)
{
    const struct x70_menu_node *node = FM_StockMenu_node(page);
    struct x70_menu_tab tabs[X70_MENU_TAB_LIMIT];
    int count, index;
    memset(out, 0, sizeof *out);
    if (!node || node->value_c <= 0) return 0;
    count = x70_menu_root_tabs(node, tabs, X70_MENU_TAB_LIMIT);
    /* The rail stock draws for this menu also holds the other menu's tabs. */
    for (index = 0; index < count && out->count < FOCALIZED_PAGE_TABS; ++index)
        if (tabs[index].root == node && !tabs[index].foreign) {
            const unsigned char part = out->count++;
            out->artwork[part] = Focalized_x70TabRole(tabs[index].tab_vector);
            out->first_row[part] = tabs[index].first_row;
            out->row_count[part] = tabs[index].row_count;
            out->vector[part] = tabs[index].tab_vector;
            out->badge[part] = tabs[index].badge_color;
        }
    out->rows = (unsigned char)node->value_c;
    return out->count != 0;
}

FM_MenuId Focalized_pageArrangement(FM_MenuId page)
{
    return page == FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING) ? FM_MENU_focalized_shooting : page;
}
