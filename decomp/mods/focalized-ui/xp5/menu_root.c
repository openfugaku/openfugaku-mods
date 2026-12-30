/* The menu tree's linked body on X-Processor 5 bodies: stock's own menu,
 * read in place by lib/stock-menu-tree (the catalog of lib/stock-menu and
 * stock's texts; nothing is copied or written by hand).
 *
 * The app is opened over the shooting display, so its root is the menu
 * stock opens there, the still menu: its tabs are the app's tabs, stock's
 * eight. A mod's page goes where stock-style shows it: IN(shooting) at the
 * end of SHOOTING SETTING (the FUJIMOD page of lib/menu-projection/xp5)
 * and IN(setup) at the end of
 * SET UP. So those two places name those two tabs; every other id is the
 * tree's own. The movie and playback menus are read by the same tree and
 * are not shown yet: nothing opens the app in those modes.
 *
 * Stock's own menu shows the FUJIMOD page as the row of lib/menu/xp5-registry
 * (the projection's lists, MENU STYLE first), in SET UP on the X-E5 and in
 * SHOOTING SETTING on other bodies: the app leaves that row out and shows
 * the declared page.
 *
 * A tab stock dims (MY MENU while it is empty) stock draws grey at its
 * place in the rail and its cursor skips it: the rail shows it dimmed and
 * gives it no focus, and it is a tab like the others once it has rows.
 *
 * A tab has no artwork of stock's (absent.c): the rail shows the project's
 * own icon of what the tab is, as the catalog names it (fm_stock_menu_pages.h,
 * artwork.c). The title counts stock's screens of eight rows ("1/4"). */
#include <stdint.h>
#include "assets.h"
#include "fm_id.h"
#include "fm_menu.h"
#include "fm_menu_body.h"
#include "fm_menu_declarations.h"
#include "fm_menu_revision.h"
#include "fm_menu_stock.h"
#include "fm_stock_menu.h"
#include "fm_stock_menu_aim.h"
#include "fm_stock_menu_tree.h"
#include "menu_tabs.h"

/* The still menu's tabs the two places name, by their position in stock's
 * menu: SHOOTING SETTING is the third, SET UP the sixth. */
enum { TAB_SHOOTING = 2, TAB_SETUP = 5 };
#define SHOOTING FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING)
#define SETUP FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP)

/* Nonzero once the tree is published (Focalized_xp5MenuRegister). */
static int published;

/* The tree's id of the still menu: its root's first child where the body
 * has a shooting menu. Asked again while the tree has none (stock's menu
 * is not built yet). */
static FM_MenuId still(void)
{
    static FM_MenuId found = FM_MENU_NONE;
    FM_StockMenuPage page = 0;
    if (found == FM_MENU_NONE && FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &page) == 1)
        found = FM_StockMenuTree_getChildId(FM_StockMenuTree_getRootId(), 0);
    return found;
}

/* Stock's tab at `index`; the two of the places are kept once found. */
static FM_MenuId tab(int index)
{
    static FM_MenuId kept[2] = {FM_MENU_NONE, FM_MENU_NONE};
    FM_MenuId *slot = index == TAB_SHOOTING ? &kept[0] : index == TAB_SETUP ? &kept[1] : 0;
    FM_MenuId id;
    if (slot && *slot != FM_MENU_NONE) return *slot;
    id = still() == FM_MENU_NONE ? FM_MENU_NONE : FM_StockMenuTree_getChildId(still(), index);
    if (slot) *slot = id;
    return id;
}

static FM_MenuId inward(FM_MenuId id)
{
    if (id == SHOOTING) return tab(TAB_SHOOTING);
    if (id == SETUP) return tab(TAB_SETUP);
    return id;
}

static FM_MenuId outward(FM_MenuId id)
{
    if (id == FM_MENU_NONE) return id;
    if (id == tab(TAB_SHOOTING)) return SHOOTING;
    if (id == tab(TAB_SETUP)) return SETUP;
    return id;
}

/* Nonzero when the last of a tab's `count` rows is xp5-registry's FUJIMOD
 * row, asked whenever the tab is read. The target names the tab: SET UP on
 * the X-E5, SHOOTING SETTING on other bodies. The tab's rows are its catalog
 * page's, in the catalog's order (the tree's ids), and the registry appends
 * its row, so one row is read. The tab read here lists one row fewer: the
 * app has the declared page instead. */
static int ends_with_fujimod(int index, int count)
{
    const FM_StockMenuPage page = FM_Id_number(tab(index)) - FM_ID_STOCK_MENU_FIRST + 1u;
    struct FM_StockMenuItem item;
    return count > 0 && FM_StockMenu_row(page, (unsigned int)count - 1u, &item) == 1 &&
        item.key == (unsigned int)FM_MenuStock_attachment.page_key;
}

/* A row stock draws itself or runs (DATE/TIME, TONE CURVE, FORMAT), which
 * the tree cannot serve: none of its settings with a page of choices. It
 * leads to stock's own menu opened on it, where stock's catalog can name a
 * row its cursor can stand on for it (FM_StockMenu_aimRow: the row or the
 * row above it that opens its page; a lookup that writes nothing). MY
 * MENU's rows, the other mode's menu and rows stock dims or leaves out now
 * are refused there and stay dimmed. */
/* Nonzero for 言語/LANG., the camera's language: stock names it so in every
 * language (its name ends in "/LANG."). The app could store a choice, but
 * stock applies a language only from its own list (its texts and font
 * stay those of the language before), so the row is handed over too. */
static int is_language(const struct FM_MenuNode *node)
{
    static const char mark[] = "/LANG.";
    const char *label = node->label.utf8, *at;
    for (at = label; *at; ++at) {
        unsigned int i = 0;
        while (mark[i] && at[i] == mark[i]) ++i;
        if (!mark[i]) return 1;
    }
    return 0;
}

static int hands_over(FM_MenuId id, const struct FM_MenuNode *node)
{
    /* The tree marks a setting without a page of choices, a value stock
     * composes, as one that opens (and a command is one): those are looked
     * up, and the language setting. */
    struct FM_StockMenuItem item;
    FM_StockMenuRow row, at = 0;
    if (node->status != FM_MenuStatus_ENABLED ||
        (node->kind != FM_MenuKind_COMMAND && node->kind != FM_MenuKind_VALUE) ||
        FM_Id_number(id) < FM_ID_STOCK_MENU_FIRST || !FM_Id_item(id))
        return 0;
    row = (FM_StockMenuRow)(FM_Id_number(id) - FM_ID_STOCK_MENU_FIRST + 1u) << 16 | FM_Id_item(id);
    if (FM_StockMenu_find(row, &item) != 1) return 0;
    if (item.kind == FM_STOCK_MENU_SETTING && item.child ? !is_language(node) :
        node->kind == FM_MenuKind_VALUE && !node->opens) return 0;
    return FM_StockMenu_aimRow(row, &at) == 1;
}

enum FM_Result FM_MenuBody_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    enum FM_Result result;
    if (still() == FM_MENU_NONE || inward(id) == FM_MENU_NONE) return FM_Result_REJECTED;
    result = FM_StockMenuTree_getNode(inward(id), out);
    if (result == FM_Result_DONE) {
        out->id = id;
        out->target = outward(out->target);
        /* A picture of stock's font beside a row's name (IS MODE's movie
         * mark, AF POINT DISPLAY's frames) the app has no drawing of: the
         * row shows its name alone, where it would keep the picture's room
         * empty before it. */
        if (out->icon.kind == FM_IconKind_GLYPH && out->icon.value >= 0xe000u && out->icon.value <= 0xf8ffu &&
            Focalized_x70AssetRole(out->icon.value) == FOCAL_ASSET_NONE)
            out->icon = (struct FM_Icon){FM_IconKind_NONE, 0};
        /* Such a row reads as one that leads somewhere, with stock's
         * chevron; OK hands it to stock (StockScreen, session.c). */
        if (hands_over(id, out)) {
            out->kind = FM_MenuKind_PAGE;
            out->action = FM_ACTION_NONE;
            out->child_count = 0;
            out->detail_view = FM_VIEW_StockScreen;
            out->opens = 1;
        }
        if ((id == SHOOTING || id == SETUP) &&
            ends_with_fujimod(id == SHOOTING ? TAB_SHOOTING : TAB_SETUP, out->child_count))
            --out->child_count;
    }
    return result;
}

FM_MenuId FM_MenuBody_getChildId(FM_MenuId parent, int index)
{
    if (still() == FM_MENU_NONE) return FM_MENU_NONE;
    return outward(FM_StockMenuTree_getChildId(inward(parent), index));
}

FM_MenuId FM_MenuBody_getParentId(FM_MenuId id)
{
    if (still() == FM_MENU_NONE || id == still()) return FM_MENU_NONE;
    return outward(FM_StockMenuTree_getParentId(inward(id)));
}

FM_MenuId FM_MenuBody_getRootId(void)
{
    return still();
}

/* Stock's menu tree does nothing when a node is entered or left. */
void FM_MenuBody_enter(FM_MenuId id)
{
    (void)id;
}

void FM_MenuBody_leave(FM_MenuId id)
{
    (void)id;
}

/* Called on stock's UI task before the first read of the root (camera.c). */
void Focalized_xp5MenuRegister(void)
{
    FM_StockMenuTree_boot();
    published = 1;
    FM_MenuBody_publish();
}

/* The rail: one tab for each page of the root, in the root's order, each
 * with the role of what stock's catalog says the tab is (artwork.c draws
 * it), and dimmed where stock dims it. */
int Focalized_pageTabs(FM_MenuId page, struct Focalized_PageTabs *out)
{
    struct FM_StockMenuTreeTab found;
    if (!published || still() == FM_MENU_NONE || FM_StockMenuTree_tab(inward(page), &found) != 1) return 0;
    *out = (struct Focalized_PageTabs){.count = 1, .rows = 1, .artwork = {Focal_tabRole(found.identity)},
                                       .dimmed = found.dimmed != 0};
    return 1;
}

/* A tab's rows and title in stock's colors: SET UP and NETWORK/USB blue,
 * the shooting tabs red, as stock's own menu marks them (the rail does the
 * same by the tab's role, TabRail.c). A page that is no tab has the color
 * of the tab it is in (the app's FUJIMOD page SHOOTING's red). Asked at
 * every layout of every tab: the answers are kept for the menu's revision,
 * so a layout reads nothing of stock's. */
int Focalized_pageAccent(FM_MenuId page)
{
    static struct {
        FM_MenuId page;
        int accent;
    } kept[12];
    static FM_MenuRevision revision;
    static unsigned int count, next;
    struct FM_StockMenuTreeTab found;
    FM_MenuId at = page;
    unsigned int index, depth;
    int accent = FOCAL_ACCENT_RED;
    if (!published || still() == FM_MENU_NONE) return -1;
    if (revision != FM_Menu_revision()) {
        revision = FM_Menu_revision();
        count = next = 0;
    }
    for (index = 0; index < count; ++index)
        if (kept[index].page == page) return kept[index].accent;
    for (depth = 0; depth < 8 && at != FM_MENU_NONE; ++depth, at = FM_Menu_getParentId(at))
        if (FM_StockMenuTree_tab(inward(at), &found) == 1) {
            const enum Focal_AssetRole role = Focal_tabRole(found.identity);
            if (role == FOCAL_ASSET_TAB_SETUP || role == FOCAL_ASSET_TAB_NETWORK) accent = FOCAL_ACCENT_BLUE;
            break;
        }
    kept[next].page = page;
    kept[next].accent = accent;
    next = (next + 1u) % (sizeof kept / sizeof kept[0]);
    if (count < sizeof kept / sizeof kept[0]) ++count;
    return accent;
}

/* Stock's count of screens in the title: eight rows a screen (the tab's
 * rows per screen), stock's rows as stock lists them
 * (FM_StockMenuTree_rowScreen) and the rows the app adds to a tab (the
 * declared pages and rows at its end, IN(shooting) and IN(setup)) after
 * them. Stock's FUJIMOD row, which the app shows as the declared page,
 * keeps its place. */
int Focalized_pageCounter(FM_MenuId page, FM_MenuId row, unsigned int *screen, unsigned int *screens)
{
    /* The page's part, kept for the menu's revision: the title and the
     * list's pages ask it for every row. */
    static struct {
        FM_MenuRevision revision;
        FM_MenuId page;
        int known, extra, shown;
        uint32_t rows, page_rows;
    } last = {.page = FM_MENU_NONE};
    uint32_t at = 0, count = 0;
    int index;
    if (!published || still() == FM_MENU_NONE) return 0;
    if (last.page != page || last.revision != FM_Menu_revision()) {
        struct FM_StockMenuTreeTab found;
        struct FM_MenuNode shown, read;
        last.page = page;
        last.revision = FM_Menu_revision();
        last.known = FM_StockMenuTree_tab(inward(page), &found) == 1 && found.page_rows &&
            FM_Menu_getNode(page, &shown) == FM_Result_DONE &&
            FM_StockMenuTree_getNode(inward(page), &read) == FM_Result_DONE;
        if (last.known) {
            /* The rows the app lists beyond stock's: the model's count less
             * the tree's (none in SHOOTING SETTING, where the declared page
             * stands in stock's FUJIMOD row, which FM_MenuBody_getNode leaves out). */
            last.extra = shown.child_count - read.child_count;
            if (last.extra < 0) last.extra = 0;
            last.shown = shown.child_count;
            last.rows = found.rows;
            last.page_rows = found.page_rows;
        }
    }
    if (!last.known) return 0;
    count = last.rows + (uint32_t)last.extra;
    *screens = (count + last.page_rows - 1u) / last.page_rows;
    *screen = 0;
    if (row == FM_MENU_NONE) return 1;
    if (FM_StockMenuTree_rowScreen(row, &at, &count) == 1) {
        *screen = at;
        return 1;
    }
    /* A row the app adds: its place counted from the page's end. */
    for (index = last.shown - 1; index >= 0; --index)
        if (FM_Menu_getChildId(page, index) == row) {
            const int place = (int)last.rows + last.extra - (last.shown - index);
            *screen = place > 0 ? (unsigned int)place / last.page_rows : 0u;
            break;
        }
    return 1;
}

/* The list pages by stock's screens (MenuRows): a tab's rows by the title's
 * count, so a screen N/M holds the rows of stock's screen N/M and the rows
 * the app adds sit on the last screen (on one more where stock's last is
 * full); a page below a tab by stock's screen of each row. A page of the
 * app's own pages by what fits. */
int Focalized_rowScreen(FM_MenuId page, FM_MenuId row, unsigned int *screen)
{
    /* Asked for every row of a page at each layout: the answers are kept
     * for the menu's revision, so a layout reads nothing of stock's. */
    static struct {
        FM_MenuId page, row;
        unsigned char known, screen;
    } kept[96];
    static FM_MenuRevision revision;
    static unsigned int count, next;
    unsigned int screens = 0, index, found = 0;
    uint32_t at = 0, total = 0;
    int known;
    if (row == FM_MENU_NONE || !screen) return 0;
    if (revision != FM_Menu_revision()) {
        revision = FM_Menu_revision();
        count = next = 0;
    }
    for (index = 0; index < count; ++index)
        if (kept[index].row == row && kept[index].page == page) {
            *screen = kept[index].screen;
            return kept[index].known;
        }
    known = Focalized_pageCounter(page, row, &found, &screens) == 1;
    if (!known && FM_StockMenuTree_rowScreen(row, &at, &total) == 1) {
        known = 1;
        found = at;
    }
    kept[next].page = page;
    kept[next].row = row;
    kept[next].known = (unsigned char)known;
    kept[next].screen = (unsigned char)(found > 255u ? 255u : found);
    next = (next + 1u) % (sizeof kept / sizeof kept[0]);
    if (count < sizeof kept / sizeof kept[0]) ++count;
    *screen = found;
    return known;
}
