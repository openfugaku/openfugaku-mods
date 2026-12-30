#ifndef FM_XPP_FOCAL_MENU_STATE_H
#define FM_XPP_FOCAL_MENU_STATE_H

#include "fm_menu.h"

/* The body model's native position, including the stock list over it. */
struct FM_XppFocalMenuState {
    unsigned int tab, row, top, rail, rows, page, pages;
    unsigned int child_key, child_kind, raw_row, raw_rows;
    /* A stock value list open over the page (stock's choice popup): its table
     * key, rows and stock's focused row. The page beneath keeps its own
     * position. */
    unsigned int option_key, option_rows, option_row, option_serial;
};

extern volatile struct FM_XppFocalMenuState FM_XppFocal_menuState;
int FM_XppFocal_menuOptionLeaving(void);
unsigned int FM_XppFocal_menuGroupedRows(void);
int FM_XppFocal_treeHasOption(void);
int FM_XppFocal_groupedNativeRow(FM_MenuId id, unsigned int *row);
void FM_XppFocal_treeMirror(void);

#endif
