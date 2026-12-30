#ifndef FOCALIZED_MENU_TABS_PAGE_H
#define FOCALIZED_MENU_TABS_PAGE_H

/* MenuTabsPage's state, and the rail each body family draws beside it: a stock rail over the
 * pages on the XPP bodies whose menu the tree is (menu_tabs_stock_rail.c: X-T20, X-T2, X-E3),
 * the page tabs themselves with the body's own marks elsewhere (menu_tabs_marks.c). mod.json
 * selects one per family. */

#include "TabRail.h"
#include "focal_menu_tabs.h"
#include "menu_observation.h"
#include "fm_menu.h"

struct Focal_Theme;

/* One tab of the rail: a part of a top-level menu's rows. */
struct menu_tab {
    FM_MenuId page;
    unsigned char part, parts;  /* which of the page's tabs, and how many it has */
    unsigned char rows;         /* listed rows under each of them; 0: all under one */
    enum Focal_AssetRole artwork;
    /* What it lists of its page, as places in the page's listed rows, and
     * stock's artwork for it. */
    unsigned short first_row, row_count;
    unsigned int vector, badge;
    unsigned char dimmed;       /* the body dims and skips it */
};

struct menu_tabs {
    struct MenuPageProps props;
    struct menu_tab tabs[FOCAL_TABS];
    FM_MenuId pages[FOCAL_TABS];  /* the top-level menus the tabs were made for */
    FM_MenuId chosen;             /* the chosen tab's page */
    FM_MenuId focused;            /* the row to focus when the chosen page is first shown */
    uint32_t rail, rows;          /* the rail, and what takes focus for the rows */
    uint32_t chrome;
    /* The part of the chosen page the rail asked the rows to show. */
    int section_first, section_end;
    unsigned int section_serial;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    /* Pages that share the chosen page's arrangement: each one's group in it, in tab order. */
    FM_MenuId section_groups[FOCAL_TABS];
#endif
    unsigned char section_opened;    /* the chosen tab changed and its rows have not taken focus yet */
    unsigned char count, page_count, tab, in_rail, opened, rail_pending, rows_pending;
    /* The body's count of screens for the focused row (Focalized_pageCounter);
     * `counted` once it was asked at the first layout. */
    unsigned char screen, screens, counted;
    /* A row a screen key moved the focus to (Focalized_frontDialScreens),
     * until the rows report it focused; FM_MENU_NONE when none. */
    FM_MenuId requested;
    /* A stock rail over the pages (menu_tabs_stock_rail.c): its entries, one
     * per stock tab, each naming a page tab or the body's own screen; none
     * (rail_count 0) where the rail shows the page tabs themselves. */
    struct Focalized_RailEntry rail_entries[FOCALIZED_RAIL_ENTRIES];
    unsigned char rail_count;
    uint32_t tree_revision;
};
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)

/* Nonzero when tab `index` shows its rows in the arrangement the chosen page shows. */
int Focalized_MenuTabsPage_sharesChosen(const struct menu_tabs *tabs, int index);
#endif

/* The pages the root lists at most. */
unsigned int Focalized_MenuTabsRail_pages(void);
/* Read the rail over the pages `tabs` lists (rail_count 0: the page tabs are the rail). */
void Focalized_MenuTabsRail_read(struct menu_tabs *tabs);
/* 0 when the tree changed since the rail was read, so the pages are read again. */
int Focalized_MenuTabsRail_current(struct menu_tabs *tabs);
/* The rail slot of the chosen tab. */
unsigned int Focalized_MenuTabsRail_slot(const struct menu_tabs *tabs);
/* The page tab that moving along the rail to `slot` chooses, or -1 when it chooses none
 * (the body's own screen took the slot). */
int Focalized_MenuTabsRail_focusTab(struct menu_tabs *tabs, unsigned int slot);
/* 1 when selecting rail slot `slot` is the body's, so the rows are not entered. */
int Focalized_MenuTabsRail_choose(struct menu_tabs *tabs, unsigned int slot);
/* The rail slot a swipe in `direction` moves to, or -1 when the page tabs are the rail. */
int Focalized_MenuTabsRail_step(const struct menu_tabs *tabs, int direction);
/* Focus the chosen tab's rail member before the rail is laid out: 1 when it did. */
int Focalized_MenuTabsRail_focusPending(struct menu_tabs *tabs);
/* The rail's width and its inset from the rows. */
unsigned short Focalized_MenuTabsRail_width(const struct menu_tabs *tabs);
/* The page behind the rail and rows. */
Clay_Color Focalized_MenuTabsRail_background(const struct Focal_Theme *theme);
/* 1 where MY MENU's rows are grouped under headings. */
int Focalized_MenuTabsRail_groupsMyMenu(void);
/* The family's part of the rail's props (the page tabs `shown` with their `shapes` are set),
 * and the tabs the observation reports. */
void Focalized_MenuTabsRail_props(const struct menu_tabs *tabs, struct Focal_TabRailProps *rail,
                                  FM_MenuId *shown, struct Focalized_MenuTabShape *shapes);
#endif

