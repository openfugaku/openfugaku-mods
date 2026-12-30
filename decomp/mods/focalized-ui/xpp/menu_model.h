#ifndef FOCALIZED_XPP_MENU_MODEL_H
#define FOCALIZED_XPP_MENU_MODEL_H

/* The XPP menu model the Focal root (root.c) and its native menu tree (root_menu_tree.c)
 * drive: Focal's tab and section state (menu_state.c and xpp-menu-model), its Q views, and
 * stock's current menu table (lib/menu/xpp). */

#include "fm_id.h"
#include "sections.h"

struct Focal_Theme;
struct Focalized_QContent;

extern int FM_XppFocal_menuModelPrepare(void);

extern void Focalized_MenuStack_requestBack(void);

extern const char *FM_XppFocal_editorCaption(unsigned int resource);
extern void FM_XppFocal_menuReset(const struct Focal_Theme *theme, unsigned int height);
/* The menu's row pitch follows the theme's; also while the menu is open. */
extern void FM_XppFocal_menuPitch(const struct Focal_Theme *theme, unsigned int height);
extern void FM_XppFocal_menuReleaseGrouping(void);
extern void FM_XppFocal_menuResolveNative(unsigned int *tab, unsigned int *row);
extern void FM_XppFocal_menuPlaceNative(unsigned int tab, unsigned int row);
extern int FM_XppFocal_menuGrouped(void);
extern void FM_XppFocal_menuInvalidate(void);
extern void FM_XppFocal_menuMove(int direction);
extern void FM_XppFocal_menuTabStep(int direction);
extern int FM_XppFocal_menuShown(void);
extern int FM_XppFocal_menuFocusRail(int rail);
extern void FM_XppFocal_menuOwnPlace(unsigned int tab, unsigned int row, int rail);
extern void FM_XppFocal_menuSelectTab(unsigned int tab);
extern int FM_XppFocal_menuFocusNative(unsigned int tab, unsigned int row);
extern int FM_XppFocal_menuFocusRow(unsigned int row);
extern int FM_XppFocal_menuTopLevel(void);
extern unsigned int FM_XppFocal_menuOwnRaw(unsigned int tab, unsigned int row);
extern int FM_XppFocal_menuOwnSelectable(unsigned int tab, unsigned int row);
extern unsigned int FM_XppFocal_menuOwnRowOfRaw(unsigned int tab, unsigned int raw);
extern int FM_XppFocal_menuRailFocused(void);
extern unsigned int FM_XppFocal_menuTab(void);
extern unsigned int FM_XppFocal_menuFocus(void);
extern unsigned int FM_XppFocal_menuRowCount(unsigned int tab);
extern unsigned int FM_XppFocal_menuVisibleRowProperty(unsigned int tab, unsigned int row);
extern unsigned int FM_XppFocal_menuChildPrepare(const void *table, unsigned int key);
extern int FM_XppFocal_menuEngineChild(const void *table);
extern int FM_XppFocal_menuMirrorsTable(const void *table, unsigned int key,
                                        unsigned int raw_row);
extern int FM_XppFocal_menuPageChoice(unsigned int visible, unsigned int *current);
extern void FM_XppFocal_menuSectionRefresh(void);
extern unsigned int FM_XppFocal_menuChildVisibleRows(void);
extern unsigned int FM_XppFocal_menuChildVisibleCursor(void);
extern unsigned int FM_XppFocal_menuChildRawRows(void);
extern void FM_XppFocal_menuChildReset(void);
extern unsigned int FM_XppFocal_menuCoveredKey(void);
extern int FM_XppFocal_menuChildSync(unsigned int key, unsigned int kind,
                                       unsigned int row, unsigned int visible_rows,
                                       unsigned int raw_row, unsigned int raw_rows);
extern void FM_XppFocal_menuChildClear(void);
/* Rows, values and section pages Focal runs itself in REC and SET-UP. */
extern int FM_XppFocal_menuOwnMode(void);
extern int FM_XppFocal_myMenuList(const void *table);
extern int FM_XppFocal_menuSectionActive(void);
extern int FM_XppFocal_menuSectionLevel(struct FM_XppFocalSectionLevel *out);
extern unsigned int FM_XppFocal_menuSectionPath(FM_MenuId *path, FM_MenuId *focused);
extern unsigned int FM_XppFocal_menuSectionOpen(unsigned int tab, unsigned int visible,
                                                  unsigned int top, unsigned int *current);
extern int FM_XppFocal_menuSectionClose(void);
extern int FM_XppFocal_menuSectionMove(int direction);
extern int FM_XppFocal_menuSectionFocus(unsigned int visible);
extern void FM_XppFocal_menuSectionReset(void);
extern unsigned int FM_XppFocal_menuSectionNext(unsigned int tab, unsigned int visible,
                                                  const void *table, unsigned int key, int *last);
extern int FM_XppFocal_menuSectionSync(void);
/* The open scale is a display adjustment: its page shows the live image
 * behind the shared slider. */
extern int FM_XppFocal_sliderLivePreview(void);
extern int FM_XppFocal_sliderNeedsFinder(void);
extern int FM_XppFocal_sliderFinderStep(int open);
extern unsigned int FM_XppFocal_menuTop(void);
extern void FM_XppFocal_menuTopSet(unsigned int top);
extern int FM_XppFocal_qTable(const void *table, unsigned int key);
extern int FM_XppFocal_qSync(const void *table, unsigned int row);
extern void FM_XppFocal_qReset(void);
extern const struct Focalized_QContent *FM_XppFocal_qContent(void);
extern unsigned int Focalized_qFocused(void);
extern void Focalized_QView(const struct Focalized_QContent *content);
extern int FM_XppFocal_qEditGridTable(const void *table, unsigned int key);
extern int FM_XppFocal_qEditListTable(const void *table, unsigned int key);
extern int FM_XppFocal_qEditSyncGrid(const void *table, unsigned int row);
extern int FM_XppFocal_qEditSyncList(const void *table, unsigned int cursor, unsigned int rows);
/* Stock's function list of a held Fn button. Sync: 1 when something shown
 * changed, -1 when the page cannot draw the list. */
extern int FM_XppFocal_fnListTable(const void *table, unsigned int key);
extern int FM_XppFocal_fnListSync(const void *table, unsigned int rows);
extern void FM_XppFocal_qEditReset(void);
extern unsigned int FM_XppFocal_qEditFocus(void);
extern int FM_XppFocal_qEditNeedsCover(void);
extern void FM_XppFocal_qEditScreen(void);
extern unsigned int xpp_menu_current_visible_row_count(void);
extern unsigned int xpp_menu_current_visible_cursor(void);
extern unsigned int xpp_menu_current_raw_row_count(void);
extern unsigned int xpp_menu_current_visible_row(unsigned int visible_row);
extern int xpp_menu_current_row_selectable(unsigned int raw_row);
extern int xpp_menu_post_key(unsigned int code);
extern int xpp_menu_post_checked_key(unsigned int code, int (*check)(void));
/* lib/menu/navigation: whether the menu on screen is one a route opened (weak:
 * a card without a routing mod never asks), and whether the route is still
 * moving the menu's cursors. */
extern int xpp_menu_route_owned(void) __attribute__((weak));
extern int xpp_menu_route_running(void) __attribute__((weak));
extern unsigned int FM_XppFocal_menuTabCount(void);
extern void FM_XppFocal_menuFinishOptionExit(void);

#endif
