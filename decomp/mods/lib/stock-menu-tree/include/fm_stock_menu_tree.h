#ifndef FM_STOCK_MENU_TREE_H
#define FM_STOCK_MENU_TREE_H

/* Stock's menu catalog (lib/stock-menu) as a menu tree and its setting rows
 * as actions, on any body whose catalog answers the reads below and whose
 * stock settings part changes a setting by stock's own numbers
 * (fm_stock_settings_native.h). Nothing here moves stock's own menu.
 *
 * The root lists the menus the body has, in the order shooting, movie,
 * playback, set-up. A menu's rows are its tabs, a tab's rows stock's rows in
 * stock's order. Texts are stock's own in the language stock runs in, read
 * through stock-resources when a node is read; a picture of stock's font in
 * a text is left out of the text, and the first one is the node's icon.
 *
 * A row that opens a page is that page (the first row that opens it) or a
 * link to it. A setting row is a value whose action is the row's own id:
 * its value is what stock writes beside the row for the choice in use, a
 * text, an artwork or one picture of stock's font (empty when no choice has
 * the key stock answers, which stock's menu then maps itself), and its options are the rows of the page of choices
 * the catalog names, with stock's caption, artwork, description and whether
 * stock allows the choice now. A setting without a page of choices is a
 * screen stock draws itself: a value that opens, without options. A row
 * stock dims reads disabled, a row stock leaves out hidden.
 *
 * A choice that stands for a page of choices of its own (FILM SIMULATION's
 * ACROS) lists that page's choices in its place, with the keys
 * FM_STOCK_MENU_TREE_NESTED_KEY(choice's key, inner key).
 *
 * Applying an option of a setting row hands stock the change as stock's own
 * menu makes it: the page's setting and the choice's key, for a nested
 * choice the inner page's setting and the inner key. It is accepted once
 * stock has the change (or already shows the choice), and rejected for a
 * row or choice stock dims, a row of a menu that is not the camera's mode's
 * (FM_StockMenu_modeRoot), a setting the body does not change this way, and
 * while stock works on an earlier change (the action reads busy; the same
 * option can be applied again later). An option that cannot be taken for
 * any of these reasons reads not allowed, so a setting the body does not
 * change shows its choices as a read-only list. Commands and screens stock
 * draws itself (a setting without a page of choices) read disabled: they
 * are stock's alone.
 *
 * Ids last until power off: page numbers are the catalog's, placed at
 * FM_ID_STOCK_MENU_FIRST. Every call runs on the UI task. */
#include <stdint.h>
#include "fm_action.h"
#include "fm_menu.h"

#define FM_STOCK_MENU_TREE_NESTED_KEY(group, key) \
    (0x40000000u | (((uint32_t)(group) & 0x3fffu) << 16) | ((uint32_t)(key) & 0xffffu))

/* The tree's nodes, answered as lib/menu-tree asks its linked body
 * (fm_menu_body.h): the body of a camera whose menu is this tree answers
 * FM_MenuBody_getNode and the others with these, as they are or with its
 * own ids for some pages. Entering and leaving a node does nothing here. */
enum FM_Result FM_StockMenuTree_getNode(FM_MenuId id, struct FM_MenuNode *out);
FM_MenuId FM_StockMenuTree_getChildId(FM_MenuId parent, int index);
FM_MenuId FM_StockMenuTree_getParentId(FM_MenuId id);
FM_MenuId FM_StockMenuTree_getRootId(void);

const struct FM_ActionProvider *FM_StockMenuTree_actions(void);

/* With `keep` nonzero, texts keep the pictures of stock's font where stock
 * writes them (for an app that draws with stock's font): a name is stock's
 * own, not the body's words for its pictures, and its first picture is no
 * icon. Nodes read afterwards follow it (publish a menu revision). UI task. */
void FM_StockMenuTree_keepPictures(int keep);
int FM_StockMenuTree_picturesKept(void);

/* Register the actions for the stock menu id range. Call once, on the UI
 * task, before the body publishes its tree (FM_MenuBody_publish). */
void FM_StockMenuTree_boot(void);

/* At a UI message of stock's own, outside a layout (a display update's
 * end), and with `opening` nonzero right before the menu is shown: asks
 * stock for the outcome of the change it works on and, when stock decided
 * one, publishes a new menu revision so the rows are read again. An
 * opening always publishes one: stock's own changes (a dial, stock's own
 * menu) advance nothing, so the rows are read afresh. Nothing is posted to
 * wait for stock. UI task. */
void FM_StockMenuTree_serve(int opening);

/* A setting may have changed behind the tree (a state of the body went to
 * stock: a dial, a switch): the options kept from earlier reads are read
 * afresh. Every change the tree hands to stock, every outcome serve finds
 * and every opening does the same by itself. UI task. */
void FM_StockMenuTree_forget(void);

/* 1 while stock still works on the change handed to it last (its outcome
 * not yet asked as decided): stock is busy with it and leaves the screen's
 * rest for it, which is no leave of its own. UI task. */
int FM_StockMenuTree_changing(void);

/* Stock's presentation of a page of the tree, where the body's catalog says
 * it (fm_stock_menu_pages.h): for a tab (a row of a menu, `page` being the
 * tab's page id as the tree answers it) which of stock's tabs it is; for any
 * page the title stock writes above it, the rows stock lists and how many
 * rows stock shows on one screen, so the screens stock counts in its title
 * ("1/4"): pages = ceil(rows / page_rows).
 *
 * `identity` is an enum FM_StockMenuTab (FM_STOCK_MENU_TAB_NONE for a page
 * that is no tab), `menu` the enum FM_StockMenuRoot of the menu the tab is
 * in. `dimmed`: stock's availability of the tab row is dimmed (MY MENU
 * while it holds no row) and stock draws the tab grey in its rail. `title` is stock's title text without the
 * pictures of its font (the first is `glyph`, the tab's own picture);
 * empty where stock keeps none (MY MENU). A count the catalog does not
 * answer is 0.
 *
 * 1 when `page` is a page of the tree, 0 otherwise, -1 for a null `out`.
 * UI task. */
struct FM_StockMenuTreeTab {
    uint32_t identity, menu, dimmed;
    uint32_t rows, page_rows, pages;
    uint32_t glyph;
    struct FM_Text title;
};
int FM_StockMenuTree_tab(FM_MenuId page, struct FM_StockMenuTreeTab *out);

/* The screen of its page row `row` (a child id the tree answers) is on,
 * counted from 0 as stock counts them (row's place among the rows stock
 * lists, divided by the page's rows per screen), and the page's count.
 * 1, 0 when the id names no row or the catalog has no rows per screen, -1
 * for a null argument. */
int FM_StockMenuTree_rowScreen(FM_MenuId row, uint32_t *screen, uint32_t *screens);

/* Stock's own menu at a row of the tree: a screen stock draws itself
 * (DATE/TIME, TONE CURVE, FORMAT, ...) is reached by stock's menu standing
 * on its row, the user then pressing MENU/OK as in stock's menu.
 *
 * Writes stock's remembered menu position (fm_stock_menu_aim.h) for `id` (a
 * row or a page the tree answers) and answers where stock's cursor will
 * stand: `at` (may be null) takes the tree id of that row, `id` itself or,
 * for a row stock's position cannot name (a row of a page below a tab, of
 * Bluetooth/SMARTPHONE SETTING, ...), the nearest row above it that opens
 * its page. `before` (may be null) takes stock's position as it was.
 *
 * 1: written; the caller closes its own screen and hands stock one MENU/OK
 * press (press and release, as the user's MENU/OK) on the UI task, and stock
 * opens its menu on that row. 0: no row of stock's menu can stand for `id`
 * (a tab, MY MENU, the playback menu, another mode's menu, a row stock dims
 * or leaves out, a body without the position); nothing written.
 * FM_STOCK_MENU_AIM_BUSY: the shooting display is not at rest (a menu, the
 * Q menu, playback, a screen of stock's is up); nothing written.
 *
 * Stock keeps the position as its own: the user's walk moves it, and stock
 * stores where its menu is left. FM_StockMenu_restoreMark(before) at rest,
 * after the user came back, puts the user's old position back. UI task. */
struct FM_StockMenuMark;
int FM_StockMenuTree_openStockAt(FM_MenuId id, FM_MenuId *at, struct FM_StockMenuMark *before);

/* How much was read and changed since power on, for measurements:
 * changes handed to stock, and applies refused because the row or the
 * choice is dimmed, the row is of another mode's menu, the row or setting
 * is not one changed this way, stock was busy, or stock refused; outcomes
 * seen committed and failed; revisions published for a decided change and
 * for an opening. */
struct FM_StockMenuTreeState {
    uint32_t nodes, options, texts, refused;
    uint32_t applied, apply_dimmed, apply_mode, apply_kind, apply_busy, apply_refused;
    uint32_t committed, failed, decided, openings;
    uint32_t walks; /* walks over a setting's choices, each a status read per choice */
};
extern struct FM_StockMenuTreeState FM_StockMenuTree_state;

#endif
