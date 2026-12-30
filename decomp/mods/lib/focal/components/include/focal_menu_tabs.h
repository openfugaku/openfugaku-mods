#ifndef FOCAL_MENU_TABS_H
#define FOCAL_MENU_TABS_H

#include "focal_list_page.h"

#define FOCALIZED_PAGE_TABS 8

struct Focalized_PageTabs {
    unsigned char count;   /* the tabs the rail shows for the page */
    unsigned char rows;    /* the listed rows under each; the last takes the rest */
    enum Focal_AssetRole artwork[FOCALIZED_PAGE_TABS];
    /* What each tab lists of the page, as places in its listed rows, and
     * stock's own rail artwork for it: its icon and its mode box color (0
     * for the theme's). */
    unsigned short first_row[FOCALIZED_PAGE_TABS];
    unsigned short row_count[FOCALIZED_PAGE_TABS];
    unsigned int vector[FOCALIZED_PAGE_TABS];
    unsigned int badge[FOCALIZED_PAGE_TABS];
    /* The page's tabs are shown dimmed and take no focus: the body dims
     * and skips the page (stock's MY MENU while it is empty). */
    unsigned char dimmed;
};

#define FOCALIZED_RAIL_ENTRIES 8
#define FOCALIZED_RAIL_NONE 0xff

struct Focalized_RailEntry {
    unsigned int glyph;      /* the stock tab title's icon glyph */
    unsigned char tab;       /* the stock tab it shows */
    unsigned char page;      /* index among the menu's tree pages, or FOCALIZED_RAIL_NONE */
    unsigned char accent;    /* enum Focal_AccentKind of the entry */
    unsigned char divider;   /* a rule above this entry (the camera's SET UP) */
    unsigned char dimmed;    /* paint in disabled ink while remaining focusable */
    unsigned int icon;       /* a mod's vector icon drawn in place of the glyph, or 0 */
};

/* A mod's own icons for the rail of the camera's stock tabs: `icons` answers a list of
 * FOCALIZED_RAIL_ENTRIES vector IDs in rail order, or 0 while the camera's pictograms
 * stay. The menu asks each time it draws its rail. One mod at a time. */
void Focalized_setRailIcons(const unsigned int *(*icons)(void));
const unsigned int *Focalized_railIcons(void);


#endif
