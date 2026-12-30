/* Native menu position shared by the tree and stock transactions. */
#include "menu_state.h"

#include "../appearance_style.h"
#include "../MenuStack.h"
#include "fm_xpp_menu_rows.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "menu_arrangement.h"
#include "sections.h"
#include "xpp_focal_menu.h"
#include "fm_menu_revision.h"
#include <string.h>

extern unsigned int FM_XppFocal_menuTabCount(void);
extern unsigned int FM_XppFocal_menuRowCount(unsigned int tab);
extern unsigned int FM_XppFocal_menuTabPageSize(unsigned int tab);
extern unsigned int FM_XppFocal_menuChildPageSize(void);
extern int FM_XppFocal_menuOptionRow(unsigned int row, struct Focal_Row *out);
extern void FM_XppFocal_ownListClose(void);
extern int FM_XppFocal_myMenuPage(void);
extern void FM_XppFocal_menuStatesInvalidate(void);
extern unsigned int FM_XppFocal_menuOwnRowCount(unsigned int tab);
extern unsigned int FM_XppFocal_menuOwnRawRows(unsigned int tab);
extern unsigned int FM_XppFocal_menuOwnRaw(unsigned int tab, unsigned int row);
extern int FM_XppFocal_menuOwnSelectable(unsigned int tab, unsigned int row);
/* The section page Focal owns and shows instead of stock's copy. */
extern int FM_XppFocal_menuSectionLevel(struct FM_XppFocalSectionLevel *out);
extern void FM_XppFocal_menuSectionRefresh(void);
extern int FM_XppFocal_menuSectionActive(void);
extern void FM_XppFocal_menuSectionReset(void);
extern void FM_XppFocal_menuSectionTopSet(unsigned int top);

enum { XPP_FOCAL_SCREEN_ROWS_PER_PAGE = 7, XPP_FOCAL_CHILD_KIND_SECTION = 1,
       XPP_FOCAL_CHILD_KIND_VALUES = 2 };

volatile struct FM_XppFocalMenuState FM_XppFocal_menuState;
static unsigned int grouped_count, grouped_pitch, grouped_heading, grouped_gap, grouped_window;

static int grouped_tab(unsigned int tab)
{
    return grouped_count && tab < XPP_FOCAL_SHOOTING_TABS;
}

static unsigned int heading_height(unsigned int row)
{
    return FM_XppFocal_shootingHeading(row) ? grouped_heading + (row ? grouped_gap : 0) : 0;
}

static unsigned int grouped_offset(unsigned int row)
{
    unsigned int pixels = row * grouped_pitch;
    for (unsigned int i = 0; i < row; ++i)
        pixels += heading_height(i);
    return pixels;
}

/* The rail tab whose section holds the row. */
static unsigned int grouped_partition(unsigned int row)
{
    const struct FM_XppFocalShootingRow *shown = FM_XppFocal_shootingRow(row);
    return shown ? shown->rail : 0u;
}

static unsigned int grouped_first(unsigned int tab)
{
    unsigned int row = 0;
    while (row + 1u < grouped_count && grouped_partition(row) < tab)
        ++row;
    return row;
}

void FM_XppFocal_menuResolveNative(unsigned int *tab, unsigned int *row)
{
    if (FM_XppFocal_menuState.child_key || !grouped_tab(*tab)) return;
    const struct FM_XppFocalShootingRow *native = FM_XppFocal_shootingRow(*row);
    if (native) {
        *tab = native->tab;
        *row = native->row;
    }
}

int FM_XppFocal_menuGrouped(void) { return grouped_count != 0; }

void FM_XppFocal_menuReleaseGrouping(void)
{
    grouped_count = 0;
    FM_XppFocal_releaseShooting();
}

/* A value list closed before the next stock sync could report it. */
static int xpp_focal_option_closed;

/* The value list closes: 1 when one was open since the last sync reported. */
/* Stock sync leaves Focal's own options alone through their exit motion. */
static enum {
    XPP_FOCAL_OPTION_STOCK,
    XPP_FOCAL_OPTION_OPEN,
    XPP_FOCAL_OPTION_LEAVING,
    /* A picker presented by the shared tree publishes its position here. */
    XPP_FOCAL_OPTION_PICKER,
} xpp_focal_option_owner;

static int option_clear(void)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (xpp_focal_option_owner != XPP_FOCAL_OPTION_STOCK) return 0;
    if (state->option_key) {
        state->option_key = 0;
        state->option_rows = 0;
        state->option_row = 0;
        xpp_focal_option_closed = 1;
    }
    const int closed = xpp_focal_option_closed;
    xpp_focal_option_closed = 0;
    return closed;
}

/* The focused caption as handed to Focal's list, for native menu checks. */
struct {
    struct Focal_Text label;
    unsigned int glyph;
} FM_XppFocal_optionCaption;

static void xpp_focal_observe_option(unsigned int row)
{
    struct Focal_Row option;
    if (!FM_XppFocal_menuOptionRow(row, &option)) {
        memset(&FM_XppFocal_optionCaption, 0, sizeof FM_XppFocal_optionCaption);
        return;
    }
    FM_XppFocal_optionCaption.label = option.label;
    FM_XppFocal_optionCaption.glyph = option.icon_glyph;
}

static int option_sync(unsigned int key, unsigned int row, unsigned int rows)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (state->option_key == key && state->option_rows == rows && state->option_row == row)
        return 0;
    if (state->option_key != key || state->option_row != row) ++state->option_serial;
    state->option_key = key;
    state->option_rows = rows;
    state->option_row = row;
    return 1;
}

/* Focal's own value list over the page: `key` its table, `rows` its visible
 * rows, focus on `row`. */
void FM_XppFocal_menuOwnOptionOpen(unsigned int key, unsigned int rows, unsigned int row)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    xpp_focal_option_owner = XPP_FOCAL_OPTION_STOCK;
    (void)option_sync(key, row < rows ? row : 0u, rows);
    /* A fresh presentation always takes its row. Reopening a list that the
     * state still describes (same key and row) leaves option_sync's serial
     * unchanged, and the view would keep the focus it rendered last time. */
    ++state->option_serial;
    xpp_focal_option_owner = XPP_FOCAL_OPTION_OPEN;
    xpp_focal_observe_option(state->option_row);
}

void FM_XppFocal_menuOwnOptionFocus(unsigned int row)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (xpp_focal_option_owner != XPP_FOCAL_OPTION_OPEN || row >= state->option_rows || row == state->option_row) return;
    state->option_row = row;
    ++state->option_serial;
    xpp_focal_observe_option(row);
}

int FM_XppFocal_menuOwnOption(void) { return xpp_focal_option_owner == XPP_FOCAL_OPTION_OPEN; }
unsigned int FM_XppFocal_menuOwnOptionRow(void) { return FM_XppFocal_menuState.option_row; }

/* The shared picker shows the same value list the X-T20 model knows as its
 * option list: publish its table and focused row so tools, and the model's
 * own row readers, see the list stock's popup would describe. It is not the
 * X-T20 screen's list: the shared view draws it, and taking the keys stays
 * with the tree. */
void FM_XppFocal_menuPickedOption(unsigned int key, unsigned int rows, unsigned int row)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (xpp_focal_option_owner != XPP_FOCAL_OPTION_STOCK && xpp_focal_option_owner != XPP_FOCAL_OPTION_PICKER) return;
    if (!key || !rows) return;
    (void)option_sync(key, row < rows ? row : 0u, rows);
    xpp_focal_observe_option(state->option_row);
    xpp_focal_option_owner = XPP_FOCAL_OPTION_PICKER;
}

void FM_XppFocal_menuPickedOptionClosed(void)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (xpp_focal_option_owner != XPP_FOCAL_OPTION_PICKER) return;
    state->option_key = 0;
    state->option_rows = 0;
    state->option_row = 0;
    xpp_focal_option_owner = XPP_FOCAL_OPTION_STOCK;
}

void FM_XppFocal_menuOwnOptionClose(void)
{
    if (xpp_focal_option_owner == XPP_FOCAL_OPTION_OPEN)
        xpp_focal_option_owner = XPP_FOCAL_OPTION_LEAVING;
}

void FM_XppFocal_menuFinishOptionExit(void)
{
    if (xpp_focal_option_owner != XPP_FOCAL_OPTION_LEAVING) return;
    FM_XppFocal_ownListClose();
    xpp_focal_option_owner = XPP_FOCAL_OPTION_STOCK;
    (void)option_clear();
}

/* Stock's page size for the list the header describes (the tab's table or
 * the open child list), and its raw cursor position. Stock numbers its pages
 * from the table's raw rows: AF/MF's page 2 starts at raw row 10 because four
 * rows are hidden from the cursor map; the page header follows that. */
static unsigned int xpp_focal_page_size = 8;

int FM_XppFocal_menuOptionLeaving(void)
{
    return xpp_focal_option_owner == XPP_FOCAL_OPTION_LEAVING;
}

unsigned int FM_XppFocal_menuGroupedRows(void)
{
    return grouped_count;
}
static void publish(unsigned int rows)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    unsigned int per_page = xpp_focal_page_size ? xpp_focal_page_size : 8u;
    unsigned int pages = state->raw_rows ?
        (state->raw_rows + per_page - 1u) / per_page : 0u;
    unsigned int page = state->raw_row / per_page;
    /* MY MENU SETTING counts only the occupied slots for paging. */
    if (FM_XppFocal_myMenuPage()) {
        if (XPP_FOCAL_SCREEN_ROWS_PER_PAGE < per_page)
            per_page = XPP_FOCAL_SCREEN_ROWS_PER_PAGE;
        pages = rows ? (rows + per_page - 1u) / per_page : 0u;
        page = state->row / per_page;
    }
    if (page >= pages) page = pages ? pages - 1u : 0u;
    state->rows = rows;
    if (!state->child_key && grouped_tab(state->tab)) {
        state->page = state->tab;
        state->pages = XPP_FOCAL_SHOOTING_TABS;
        return;
    }
    state->pages = pages;
    state->page = page;
}

/* The rows' values may have changed (a stock screen applied one, or lib/menu relabelled a
 * catalog item's value rows after this page was built). The list keeps each row's layout
 * while the tree's revision stands, so a new value shows only after the revision advances
 * (a WHITE BALANCE chosen in the shared picker kept the old row until the menu reopened).
 * Rows laid out in an older revision take no tap and no OK, so the shared menu lays them out
 * again: stock's table changing under a still page left every row dead until another key. */
void FM_XppFocal_menuInvalidate(void)
{
    FM_XppFocal_menuStatesInvalidate();
    FM_XppFocal_menuSectionRefresh();
    FM_Menu_advanceRevision();
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    Focalized_MenuStack_changed();
#endif
}

void FM_XppFocal_menuApplyGrouping(void)
{
    const int want = grouped_pitch && FM_XppFocal_groupedShootingRequested();
    if (want == (grouped_count != 0)) return;
    FM_XppFocal_menuReleaseGrouping();
    if (want) grouped_count = FM_XppFocal_arrangeShooting();
    FM_XppFocal_menuInvalidate();
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    FM_FocalHost_redraw();
#endif
}

/* A catalog item changed its option captions. */
void xpp_menu_labels_changed(void)
{
    FM_XppFocal_menuInvalidate();
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    FM_FocalHost_redraw();
#endif
}

void FM_XppFocal_menuPitch(const struct Focal_Theme *theme, unsigned int height)
{
    grouped_pitch = (unsigned int)Focalized_groupedMenuPitch(theme, height);
    grouped_window = grouped_pitch ? height - theme->title_height : 0;
    grouped_heading = theme->grouped_menu.heading_height;
    grouped_gap = Focalized_groupedHeadingGap(&theme->grouped_menu);
}

void FM_XppFocal_menuReset(const struct Focal_Theme *theme, unsigned int height)
{
    FM_XppFocal_menuReleaseGrouping();
    FM_XppFocal_menuPitch(theme, height);
    if (grouped_pitch && FM_XppFocal_groupedShootingRequested())
        grouped_count = FM_XppFocal_arrangeShooting();
    FM_XppFocal_menuState.tab = 0;
    FM_XppFocal_menuState.row = 0;
    FM_XppFocal_menuState.top = 0;
    FM_XppFocal_menuState.rail = 0;
    FM_XppFocal_menuState.child_key = 0;
    FM_XppFocal_menuState.child_kind = 0;
    FM_XppFocal_menuState.raw_row = 0;
    FM_XppFocal_menuState.raw_rows = FM_XppFocal_menuRowCount(0);
    xpp_focal_page_size = FM_XppFocal_menuTabPageSize(0);
    FM_XppFocal_ownListClose();
    xpp_focal_option_owner = XPP_FOCAL_OPTION_STOCK;
    (void)option_clear();
    FM_XppFocal_menuSectionReset();
    publish(grouped_count ? grouped_count : FM_XppFocal_menuRowCount(0));
}

unsigned int FM_XppFocal_menuTab(void) { return FM_XppFocal_menuState.tab; }
unsigned int FM_XppFocal_menuFocus(void) { return FM_XppFocal_menuState.row; }
int FM_XppFocal_menuRailFocused(void) { return FM_XppFocal_menuState.rail != 0; }
/* Keep the focused row on screen: the window scrolls a row at a time. */
static void follow(unsigned int per_page)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    unsigned int rows = state->rows;
    if (state->row < state->top) state->top = state->row;
    if (!state->child_key && grouped_tab(state->tab)) {
        unsigned int end = grouped_offset(state->row + 1u);
        while (state->top < state->row && end - grouped_offset(state->top) > grouped_window)
            ++state->top;
        if (!state->rail) state->tab = grouped_partition(state->row);
        return;
    }
    if (state->row >= state->top + per_page) state->top = state->row + 1u - per_page;
    if (rows > per_page && state->top > rows - per_page) state->top = rows - per_page;
    if (rows <= per_page) state->top = 0;
}

#ifdef FM_XPP_NATIVE_FOCAL_MENU
/* A list the shared picker presents is the state's option list, but its keys
 * and its focus are the tree's, not a list the X-T20 screen shows over the
 * page. */
static int picked_option_open(void)
{
    return xpp_focal_option_owner == XPP_FOCAL_OPTION_PICKER;
}

int FM_XppFocal_treeHasOption(void)
{
    return FM_XppFocal_menuState.option_key && !picked_option_open();
}

extern int FM_XppFocal_menuSectionVisible(const struct menu_table *table, unsigned int raw);
extern int FM_XppFocal_menuSectionFocus(unsigned int visible);
int FM_XppFocal_menuSectionSync(void);

void FM_XppFocal_treeRailFollow(int rail)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (state->child_key || state->rail == (unsigned int)(rail != 0)) return;
    state->rail = rail != 0;
    publish(state->rows);
}

void Focalized_nativeMenuFollow(FM_MenuId id, unsigned int row)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (state->child_key) {
        if (FM_XppFocal_treeHasOption()) return;
        const struct menu_table *table;
        unsigned int raw;
        if (FM_XppMenu_sectionRowOf(id, 0, &table, &raw)) {
            const int visible = FM_XppFocal_menuSectionVisible(table, raw);
            if (visible >= 0 && FM_XppFocal_menuSectionFocus((unsigned int)visible))
                (void)FM_XppFocal_menuSectionSync();
        }
        return;
    }
    const int grouped = grouped_tab(state->tab);
    if ((grouped && !FM_XppFocal_groupedNativeRow(id, &row)) || row >= state->rows) return;
    state->row = row;
    const unsigned int raw = grouped ? ~0u : FM_XppFocal_menuOwnRaw(state->tab, row);
    state->raw_row = state->tab == XPP_FOCAL_MENU_MY_TAB || raw == ~0u ? row : raw;
    follow(XPP_FOCAL_SCREEN_ROWS_PER_PAGE);
    publish(state->rows);
}
#endif

/* Focal's own focus (X70 model): `tab`, visible row `row` of Focal's row map
 * and rail focus, whatever stock's cursor shows. */
void FM_XppFocal_menuOwnPlace(unsigned int tab, unsigned int row, int rail)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    unsigned int rows, raw;
    if (tab >= FM_XppFocal_menuTabCount()) return;
    rows = grouped_tab(tab) ? grouped_count : FM_XppFocal_menuOwnRowCount(tab);
    FM_XppFocal_ownListClose();
    xpp_focal_option_owner = XPP_FOCAL_OPTION_STOCK;
    (void)option_clear();
    if (state->child_key || (state->tab != tab && !(grouped_tab(state->tab) && grouped_tab(tab))))
        state->top = 0;
    if (rail && grouped_tab(tab)) state->top = row;
    state->tab = tab;
    state->child_key = 0;
    state->child_kind = 0;
    state->rail = rail != 0;
    state->rows = rows;
    state->row = !rows ? 0u : row < rows ? row : rows - 1u;
    xpp_focal_page_size = FM_XppFocal_menuTabPageSize(tab);
    /* MY MENU's raw table keeps all 16 slots: page by its items. */
    raw = grouped_tab(tab) ? ~0u : FM_XppFocal_menuOwnRaw(tab, state->row);
    if (tab == XPP_FOCAL_MENU_MY_TAB || raw == ~0u) {
        state->raw_row = state->row;
        state->raw_rows = rows;
    } else {
        state->raw_row = raw;
        state->raw_rows = FM_XppFocal_menuOwnRawRows(tab);
    }
    follow(XPP_FOCAL_SCREEN_ROWS_PER_PAGE);
    publish(rows);
}

void FM_XppFocal_menuPlaceNative(unsigned int tab, unsigned int row)
{
    if (grouped_tab(tab)) {
        for (unsigned int i = 0; i < grouped_count; ++i) {
            const struct FM_XppFocalShootingRow *native = FM_XppFocal_shootingRow(i);
            if (native->tab == tab && native->row == row) {
                FM_XppFocal_menuOwnPlace(grouped_partition(i), i, 0);
                return;
            }
        }
        row = grouped_first(tab);
    }
    FM_XppFocal_menuOwnPlace(tab, row, 0);
}

static int display_selectable(unsigned int tab, unsigned int row)
{
    FM_XppFocal_menuResolveNative(&tab, &row);
    return FM_XppFocal_menuOwnSelectable(tab, row);
}

/* The first selectable row of `tab` from `row` on (wrapping), or `row`. */
static unsigned int own_selectable(unsigned int tab, unsigned int row, int direction)
{
    unsigned int rows = grouped_tab(tab) ? grouped_count : FM_XppFocal_menuOwnRowCount(tab);
    unsigned int next = row;
    if (!rows) return 0;
    if (next >= rows) next = 0;
    for (unsigned int checked = 0; checked < rows; ++checked) {
        if (display_selectable(tab, next)) return next;
        next = direction < 0 ? (next + rows - 1u) % rows : (next + 1u) % rows;
    }
    return row < rows ? row : 0u;
}

/* UP/DOWN and the rear dial: rows (skipping disabled ones, as stock's cursor
 * does), or tabs while the rail has focus. */
void FM_XppFocal_menuSelectTab(unsigned int tab);

void FM_XppFocal_menuMove(int direction)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    const unsigned int tabs = FM_XppFocal_menuTabCount();
    if (!direction || !tabs) return;
    if (state->rail) {
        unsigned int tab = direction < 0 ? (state->tab + tabs - 1u) % tabs :
                                           (state->tab + 1u) % tabs;
        FM_XppFocal_menuSelectTab(tab);
    } else {
        unsigned int rows = state->rows, next;
        if (!rows) return;
        next = direction < 0 ? (state->row + rows - 1u) % rows : (state->row + 1u) % rows;
        FM_XppFocal_menuOwnPlace(state->tab, own_selectable(state->tab, next, direction), 0);
    }
}

/* The front dial: the next or previous tab, keeping row focus. */
void FM_XppFocal_menuTabStep(int direction)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    unsigned int rail = state->rail;
    state->rail = 1;
    FM_XppFocal_menuMove(direction);
    state->rail = rail;
    publish(state->rows);
}

/* A tapped tab: the rail takes focus on it. */
void FM_XppFocal_menuSelectTab(unsigned int tab)
{
    FM_XppFocal_menuOwnPlace(tab, own_selectable(tab, grouped_tab(tab) ? grouped_first(tab) : 0, 1), 1);
}

/* Focus on `row` of stock's tab, which the grouped shooting list shows elsewhere. 1 when it can be chosen. */
int FM_XppFocal_menuFocusNative(unsigned int tab, unsigned int row)
{
    if (!FM_XppFocal_menuOwnSelectable(tab, row)) return 0;
    FM_XppFocal_menuPlaceNative(tab, row);
    unsigned int at_tab = FM_XppFocal_menuState.tab, at_row = FM_XppFocal_menuState.row;
    FM_XppFocal_menuResolveNative(&at_tab, &at_row);
    return at_tab == tab && at_row == row;
}

/* A tapped row: the rows take focus on it. 1 when it can be chosen. */
int FM_XppFocal_menuFocusRow(unsigned int row)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (row >= state->rows || !display_selectable(state->tab, row)) return 0;
    FM_XppFocal_menuOwnPlace(state->tab, row, 0);
    return 1;
}

/* LEFT focuses the rail, RIGHT (or OK on the rail) the rows. 1 when it moved. */
int FM_XppFocal_menuFocusRail(int rail)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if ((state->rail != 0) == (rail != 0)) return 0;
    if (!rail && !state->child_key) {
        if (!state->rows) return 0;
        FM_XppFocal_menuOwnPlace(state->tab, own_selectable(state->tab, state->row, 1), 0);
        return 1;
    }
    state->rail = rail != 0;
    publish(state->rows);
    return 1;
}

int FM_XppFocal_menuChildSync(unsigned int key, unsigned int kind,
                                unsigned int row, unsigned int visible_rows,
                                unsigned int raw_row, unsigned int raw_rows)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (!key || !kind || !visible_rows || row >= visible_rows || raw_row >= raw_rows)
        return 0;
    /* A value list opens over the page it was chosen from, as stock's popup. */
    if (kind == XPP_FOCAL_CHILD_KIND_VALUES && (state->child_key || state->rows))
        return option_sync(key, row, visible_rows);
    const int closed = option_clear();
    if (!closed && state->child_key == key && state->child_kind == kind &&
        state->rows == visible_rows && state->row == row &&
        state->raw_row == raw_row && state->raw_rows == raw_rows)
        return 0;
    if (state->child_key != key) state->top = 0;
    state->child_key = key;
    state->child_kind = kind;
    state->raw_row = raw_row;
    state->raw_rows = raw_rows;
    xpp_focal_page_size = FM_XppFocal_menuChildPageSize();
    state->rail = 0;
    state->rows = visible_rows;
    state->row = row;
    follow(XPP_FOCAL_SCREEN_ROWS_PER_PAGE);
    publish(visible_rows);
    return 1;
}

void FM_XppFocal_menuChildClear(void)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    /* Reported by the sync that follows. */
    if (option_clear()) xpp_focal_option_closed = 1;
    if (!state->child_key) return;
    state->child_key = 0;
    state->child_kind = 0;
    state->raw_row = 0;
    state->raw_rows = FM_XppFocal_menuRowCount(state->tab);
    xpp_focal_page_size = FM_XppFocal_menuTabPageSize(state->tab);
    state->row = 0;
    state->top = 0;
    state->rows = FM_XppFocal_menuRowCount(state->tab);
    publish(state->rows);
}

/* ---- Section levels Focal owns ----------------------------------------- */
/* Show a section page Focal owns (letters rail off the page, as on stock):
 * the model holds its rows, focus and scroll; the page follows them. 1 when a
 * level is shown. */
int FM_XppFocal_menuSectionSync(void)
{
    volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    struct FM_XppFocalSectionLevel level;
    if (!FM_XppFocal_menuSectionLevel(&level)) return 0;
    int closed = option_clear();
    if (!closed && state->child_key == level.key && state->child_kind == XPP_FOCAL_CHILD_KIND_SECTION &&
        state->tab == level.tab && state->raw_row == level.raw_row &&
        state->raw_rows == level.raw_rows && state->rows == level.rows &&
        state->row == level.row && state->top == level.top && !state->rail)
        return 0;
    if (state->child_key != level.key) state->top = level.top;
    state->tab = level.tab;
    state->child_key = level.key;
    state->child_kind = XPP_FOCAL_CHILD_KIND_SECTION;
    state->raw_row = level.raw_row;
    state->raw_rows = level.raw_rows;
    state->rail = 0;
    state->rows = level.rows;
    state->row = level.row;
    xpp_focal_page_size = level.page_size;
    follow(XPP_FOCAL_SCREEN_ROWS_PER_PAGE);
    FM_XppFocal_menuSectionTopSet(state->top);
    publish(level.rows);
    return 1;
}

unsigned int FM_XppFocal_menuTop(void) { return FM_XppFocal_menuState.top; }

void FM_XppFocal_menuTopSet(unsigned int top) { FM_XppFocal_menuState.top = top; }
/* Focal's rail or a tab's rows are shown (no section, no value list). */
int FM_XppFocal_menuTopLevel(void)
{
    return !FM_XppFocal_menuState.child_key &&
        (!FM_XppFocal_menuState.option_key || xpp_focal_option_owner == XPP_FOCAL_OPTION_LEAVING);
}
