#ifndef FM_STOCK_MENU_NATIVE_H
#define FM_STOCK_MENU_NATIVE_H

#include "fm_menu.h"
#include "fm_stock_menu.h"

struct x70_menu_node;

/* The camera's menus as a menu tree: stock's tables as the camera holds
 * them, with the rows lib/menu merges in, read through lib/menu/rows.
 *
 * A page that is a named place has the place's menu id. Any other page is identified
 * by a number given to its table the first time it is named, so its id lasts
 * until power off. Any other row is identified by its page's number and its
 * place in that page's table.
 *
 * A value or command row names its action by the row's own id; the stock
 * action provider (fm_stock_action.h) answers it. A screen stock draws
 * itself is a page with no children, whose detail view (FM_StockMenu_views)
 * is what shows it.
 *
 * A mod page still declared through lib/menu is reached by a link. Entering
 * the link presents the page, which is when it has rows, and leaving the
 * link ends it. A check box that also opens such a page is a value, whose
 * action says when the page is asked for instead (FM_StockDisplay.open);
 * entered then, the row is the link to the page until it is left. */

/* Register the provider. Its top-level menus are the shooting, set-up and
 * playback anchors the body maps. */
void FM_StockMenu_boot(void);

/* Written per body: the stock node an anchor names, or null when the body
 * has none. */
const struct x70_menu_node *FM_StockMenu_anchor(FM_StockMenuPlace place);

/* Written per body: the owner and key of a row anchor, including rows
 * whose stock child pointer is null. */
int FM_StockMenu_anchorKey(FM_StockMenuPlace place, const struct x70_menu_node **page,
                           unsigned int *key);

/* Written per body: nonzero when top-level menu `anchor` does not apply in
 * the camera's current mode. The root keeps every menu; the hidden one
 * reads FM_MenuStatus_HIDDEN and keeps its id, place and children. */
int FM_StockMenu_topHidden(FM_StockMenuPlace place);

/* Written per body: the views a shown row names. `node` is the row as the
 * provider describes it; the body sets its `item_view`, for how it is drawn
 * in its page, and its `detail_view`, for what is shown when it is opened.
 * A view is a component some linked mod declares with FM_MENU_VIEW; the
 * build's "fm_menu_declarations.h" defines FM_VIEW_<Component> for each, so
 * a body names one only where it is defined. An interface without the view
 * draws the row the standard way. */
struct x70_menu_row;
void FM_StockMenu_views(const struct x70_menu_row *row, struct FM_MenuNode *node);

/* A menu interface opened the table of stock's row `row`. The stock action
 * provider answers it (fm_stock_action.h). */
void FM_StockMenu_opened(const struct x70_menu_row *row);

/* The pages that take a number: a page without an anchor is given the first
 * free number when it is first named, and a page id names its place here.
 * Tools read a number back through these; they are the provider's own
 * numbering, not a second table. */
extern const struct x70_menu_node *FM_StockMenu_pages[];
extern unsigned int FM_StockMenu_pageCount;

/* The id of the page whose rows are `node`'s table, or FM_MENU_NONE. */
FM_MenuId FM_StockMenu_id(const struct x70_menu_node *node);

/* The page opened by choice `key` in a stock option table, or 0 when the
 * option has no child page. Labels and children remain in the menu tree. */
FM_MenuId FM_StockMenu_optionPage(const struct x70_menu_node *options, unsigned int key);

/* The table whose rows page `page` lists, or null when it is not one of
 * stock's pages. */
const struct x70_menu_node *FM_StockMenu_node(FM_MenuId page);

/* The id of row `raw` of `parent`'s table, as that page lists it, or
 * FM_MENU_NONE. */
FM_MenuId FM_StockMenu_rowId(const struct x70_menu_node *parent, unsigned int raw);

/* The table and row an id names, for code that still presents the row from
 * stock's tables. Returns 0 when the id names no row. */
int FM_StockMenu_nativeRow(FM_MenuId id, const struct x70_menu_node **parent, unsigned int *raw);

#endif
