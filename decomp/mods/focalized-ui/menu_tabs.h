#ifndef FOCALIZED_MENU_TABS_H
#define FOCALIZED_MENU_TABS_H

/* How the rail shows a top-level menu. Stock's menus have a tab for each
 * screenful of rows; the menu tree lists a menu's rows as one page, so the
 * division is the interface's. */

#include "fm_menu.h"
#include "focal_menu_tabs.h"

/* Written per body: the tabs of top-level menu `page`. Returns 0 for a page
 * the body does not divide, which is one tab with the page's own icon. */
int Focalized_pageTabs(FM_MenuId page, struct Focalized_PageTabs *out);

/* A native tab rail can show several menu pages, each with its own
 * stock glyph, accent color and division into screenfuls (menu_tabs_stock_rail.c). */

/* Written per body: the stock rail for the menu whose tree page is `page`.
 * Returns the entry count, or 0 for the theme's page-tab rail. */
int Focalized_pageRail(FM_MenuId page, struct Focalized_RailEntry *out);
/* Return nonzero when the body takes over the switch to a rail entry. */
int Focalized_pageRailSelected(unsigned int tab);
/* The X-T20 rail's width and its row-side inset, or 0 for the theme's. */
unsigned short Focalized_pageRailWidth(void);
/* Read the body's retained list position and follow the focused native row. */
unsigned int Focalized_nativeMenuTop(void);
void Focalized_nativeMenuFollow(FM_MenuId id, unsigned int row);

/* Written per body: where the rows of top-level page `page` stand in the
 * body's own count of screens ("1/4" in its title), with `row` focused
 * (FM_MENU_NONE: none yet): the screen it is on, from 0, and the screens.
 * Returns 0 where the body counts none; the title then counts the page's
 * tabs. */
/* The body's screen of `row` on `page`, where the body counts screens
 * (MenuRows pages the list there): 1, else 0 (weak default). */
int Focalized_rowScreen(FM_MenuId page, FM_MenuId row, unsigned int *screen);
int Focalized_pageCounter(FM_MenuId page, FM_MenuId row, unsigned int *screen,
                          unsigned int *screens);

/* Written per body: the accent kind (enum Focal_AccentKind) a top-level
 * page's rows and title take, or -1 for the theme's tab-artwork accents. */
int Focalized_pageAccent(FM_MenuId page);

/* The arrangement a tab presents. A tab keeps the native page that owns
 * its title, artwork and session lifecycle. */
FM_MenuId Focalized_pageArrangement(FM_MenuId page);
/* An arrangement whose row position follows the body model. */
FM_MenuId Focalized_arrangementFocus(FM_MenuId page);
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* Where top-level page `page`'s rows begin in its arrangement, when one arrangement lists the rows
 * of several top-level pages one after another (the X-T3's REC tabs, one grouped SHOOTING MENU):
 * the arrangement's group that starts them. The rail then moves along the arranged rows to that
 * group, and the rows move the rail, without the rows being made again. FM_MENU_NONE: the
 * arrangement is the page's own. */
FM_MenuId Focalized_arrangementSection(FM_MenuId page);
#endif
/* The native tab page that owns the current position inside an arranged list. */
FM_MenuId Focalized_arrangementPage(FM_MenuId page);
/* The page whose tab the rail shows beside listed row `index` of that list. */
FM_MenuId Focalized_arrangementRowPage(FM_MenuId page, unsigned int index);

/* An interface-only page of flat rows appended to a native page. */
struct Focalized_AppOpening;
void Focalized_placeShootingLink(struct Focalized_AppOpening *place);
FM_MenuId Focalized_extraRows(FM_MenuId page);
FM_MenuId Focalized_extraRowLink(FM_MenuId page, FM_MenuId target);
/* Whether `row` is one of the rows added after a stock SET-UP page's own. */
int Focalized_extraRow(FM_MenuId row);
#endif

