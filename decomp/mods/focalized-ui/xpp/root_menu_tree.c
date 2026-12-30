/* The XPP Focal root's menu where Focalized UI is the body's REC and SET UP menu (X-T20 2.11,
 * X-T2 4.41, X-E3 1.32): the shared menu tree (MenuStack, MenuTabsPage) over the body's native
 * tab model, the stock-table mirror, and the native section handoffs. The X100F and X-Pro2 keep
 * stock's menu and present the mods on their own page (root_menu_page.c). The root (root.c)
 * calls the interface in root_menu.h; mod.json selects this source per body. */
#include "tap_navigation.h"
#include "scene_cover.h"
#include "confirmation.h"
#include "iq_provider.h"
#include "film_editor_provider.h"
#include "stock_text.h"
#if XPP_FOCAL_HAS_MY_MENU
#include "xpp_menu_my_menu.h"
#endif
#include "xpp_menu_cursor.h"
#include "xt20_crumbs.h"
#include "fm_task_stack.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_gesture.h"
#include "ListScreen.h"
#include "TitleBar.h"
#include "Image.h"
#include "KeyActionRow.h"
#include "Confirmation.h"
#include "focal_components.h"
#include "../input_profile.h"
#include "x70_menu.h"
#include "fm_features.h"
#include "fm_camera_state.h"
#include "focal_assets.h"
#include "focal_theme_assets.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include "xpp_focal_body.h"
#include "xpp_focal_menu.h"
#include "root_menu.h"
#include "theme.h"
#include "menu_arrangement.h"
#include "menu_state.h"
#include "xpp_gl.h"
#include "xpp_menu_layout.h"
#if !XPP_FOCAL_HAS_MY_MENU
#undef XPP_FOCAL_MY_MENU_ADD_TABLE
#define XPP_FOCAL_MY_MENU_ADD_TABLE (~0u)
#endif
#include "fm_hook.h"
#include "x70_lifetime.h"
#include "x70mod.h"
#include "sections.h"
#include "live_picker.h"
#include "banner.h"
#include "../../lib/stock-display/xpp/framing/include/fm_xpp_framing_live.h"
#if XPP_FOCAL_HAS_TEXT_FIELDS
#include "focal_text_entry.h"
#include "fm_text_entry.h"
#endif
#include <string.h>
#include "menu_model.h"

extern volatile unsigned char ui_mode;
/* The UI mode stock is switching to (ui_mode + 3), 0 when none. */
extern volatile unsigned char ui_mode_pending;
/* Stock's menu-open byte (lib/menu/xpp: menu_node +0x850). */
extern volatile unsigned char menu_open;

#include "fm_mod_menu.h"
#include "fm_xpp_menu_rows.h"
#include "../MenuStack.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#include "../my_menu_views.h"
#endif
extern int FM_XppFocal_menuTabTitle(unsigned int tab, char *out, unsigned int capacity);
extern unsigned int FM_XppFocal_menuTab(void);
extern unsigned int FM_XppFocal_menuFocus(void);

/* The tree's focused row is one the shared live picker serves; the tree owns
 * it, not the body's own picker route below. */
static int xpp_focal_live_picker_focused(void)
{
    unsigned int tab = FM_XppFocal_menuTab(), row = FM_XppFocal_menuFocus();
    FM_XppFocal_menuResolveNative(&tab, &row);
    return Focalized_xt20LivePickerRow(FM_XppMenu_rowId(tab, row), 0);
}

int FM_XppMenu_busy(void)
{
    return xpp_focal_hidden || ui_mode_pending ||
        (xpp_focal_tap.kind != XPP_FOCAL_TAP_NONE && xpp_focal_tap.kind != XPP_FOCAL_TAP_REFUSED);
}

extern void FM_XppFocal_tree(void (*closed)(void *), void *context, int suspended);
extern int Focal_Setup_active(void) __attribute__((weak));
static void xpp_focal_tree_close(void *context);
/* The stock cursor can remain on the previously visible tab until a
 * section row actually needs a native transaction. */
static const void *xpp_focal_section_stock_tab;
static FM_MenuId xpp_focal_tree_opener = FM_MENU_NONE;
static unsigned int xpp_focal_tree_generation;
/* A top-level page row pressed while stock switches its UI mode under the
 * page: no section opens until the switch ends (xpp_focal_menu_stock_arrived). */
static FM_MenuId xpp_focal_tree_waiting = FM_MENU_NONE;
extern void FM_XppFocal_treeOptions(uint32_t anchor, uint32_t underneath);
extern uint32_t FM_XppFocal_treeMirrorCell(void);

void xpp_focal_tree_reseed(void)
{
    ++xpp_focal_tree_generation;
}

static int xpp_focal_tree_mirror(void)
{
    /* A value list opens over the page stock opened it from. */
    if (FM_XppFocal_menuState.child_key && !xpp_focal_own_ready &&
        FM_XppFocal_menuState.child_key == FM_XppFocal_menuCoveredKey())
        return 1;
    return FM_XppFocal_menuState.child_key && FM_XppFocal_menuState.child_key == menu_node.key &&
        FM_XppFocal_menuChildVisibleRows() &&
        (!xpp_focal_own_ready || FM_XppFocal_myMenuList(menu_node.table));
}

static void xpp_focal_tree_close(void *context)
{
    (void)context;
    xpp_focal_close_stock();
}

enum xpp_focal_view xpp_focal_menu_view(void)
{
    if (ui_mode == XPP_UI_MODE_REC || ui_mode == XPP_UI_MODE_SETUP_REC) {
        if (xpp_focal_tree_mirror()) return XPP_FOCAL_VIEW_MIRROR;
        if (FM_XppFocal_treeHasOption() || (xpp_focal_own_ready &&
            (FM_XppFocal_menuTopLevel() || FM_XppFocal_menuSectionActive() ||
             Focalized_MenuStack_depth() > 1)))
            return XPP_FOCAL_VIEW_TREE;
    }
    return XPP_FOCAL_VIEW_STOCK;
}

static int xpp_focal_tree_active(void)
{
    /* The shared Setup pages get input before stock option and row handlers. */
    return !xpp_focal_hidden && xpp_focal_own_ready && xpp_focal_view() == XPP_FOCAL_VIEW_TREE &&
        ((Focal_Setup_active && Focal_Setup_active()) || !FM_XppFocal_treeHasOption());
}

void FM_XppFocal_treeSelectTab(unsigned int tab)
{
    xpp_focal_tree_opener = FM_MENU_NONE;
    FM_XppFocal_menuSelectTab(tab);
    /* The native MY MENU opener materializes its saved slot records.
     * The shared tree then displays the populated list. */
#if XPP_FOCAL_HAS_MY_MENU
    if (tab == XPP_FOCAL_MENU_MY_TAB && !FM_XppMenu_rowCount(tab)) {
        xpp_focal_tap_start(XPP_FOCAL_TAP_TAB, tab);
        return;
    }
#endif
    if (FM_XppFocal_menuGrouped())
        xpp_focal_steer_tab();
}

extern int FM_XppFocal_menuSectionVisible(const struct menu_table *table, unsigned int raw);

/* Whether this opening row is at the top of the native path. */
static int xpp_focal_pageOpen(FM_MenuId row, FM_MenuId *focused)
{
    FM_MenuId path[XPP_FOCAL_LEVEL_MAX], current;
    const unsigned int depth = FM_XppFocal_menuSectionPath(path, &current);
    if (!depth || path[depth - 1] != row) return 0;
    if (focused) *focused = current;
    return 1;
}

/* Open one stock section for commands, values and native screen handoffs. */
static int xpp_focal_tree_openRow(FM_MenuId row, FM_MenuId *focused)
{
    const struct menu_table *table;
    unsigned int raw, tab, visible, current;
    if (FM_XppMenu_sectionRowOf(row, 0, &table, &raw)) {
        const int shown = FM_XppFocal_menuSectionVisible(table, raw);
        if (shown < 0 || !FM_XppFocal_menuSectionFocus((unsigned int)shown)) return 0;
        tab = FM_XppFocal_menuTab();
        visible = (unsigned int)shown;
    } else {
        if (!FM_XppMenu_rowOf(row, &tab, &visible) || !FM_XppFocal_menuFocusNative(tab, visible)) return 0;
    }
    FM_XppFocal_menuFinishOptionExit();
    if (FM_XppFocal_menuSectionOpen(tab, visible, FM_XppFocal_menuTop(), &current) != 2u)
        return 0;
    xpp_focal_section_stock_tab = menu_node.table;
    if (focused) {
        struct FM_XppFocalSectionLevel level;
        if (FM_XppFocal_menuSectionLevel(&level))
            *focused = FM_XppMenu_sectionRow(row, level.raw_row);
    }
    (void)FM_XppFocal_menuSectionSync();
    return 1;
}

/* The native opening rows above the target, outermost first. */
#define XPP_FOCAL_TREE_PATH (XPP_FOCAL_LEVEL_MAX - 1)
static unsigned int xpp_focal_tree_path(FM_MenuId target, FM_MenuId *path)
{
    FM_MenuId chain[XPP_FOCAL_TREE_PATH], parent;
    const struct menu_table *table;
    unsigned int raw, count = 0, depth = 0;
    while (count < XPP_FOCAL_TREE_PATH &&
           FM_XppMenu_sectionRowOf(target, &parent, &table, &raw)) {
        chain[count++] = parent;
        target = parent;
    }
    while (count) path[depth++] = chain[--count];
    return depth;
}

static FM_MenuId xpp_focal_tree_bodyPage(FM_MenuId target)
{
    const unsigned int number = FM_Id_number(target);
    return number >= FM_ID_MOD_FIRST && number <= FM_ID_MOD_LAST ?
        FM_ModMenu_bodyPage(target) : target;
}

static int xpp_focal_tree_push(FM_MenuId target, const FM_MenuId *path,
                               unsigned int depth, FM_MenuId *focused)
{
    unsigned int opened = 0, index = 0;
    if (xpp_focal_pageOpen(target, focused)) return 0;
    for (unsigned int ancestor = depth; ancestor > 0; --ancestor) {
        if (xpp_focal_pageOpen(path[ancestor - 1], 0)) {
            index = ancestor;
            break;
        }
    }
    for (; index <= depth; ++index) {
        const int opened_row = index < depth ? xpp_focal_tree_openRow(path[index], 0) :
            xpp_focal_tree_openRow(target, focused);
        if (!opened_row) {
            for (; opened; --opened) xpp_focal_own_section_back();
            if (!FM_XppFocal_menuSectionActive()) xpp_focal_section_stock_tab = 0;
            return -1;
        }
        ++opened;
    }
    return (int)opened;
}

#ifdef FM_MENU_my_menu
/* A linked section borrows the native tab while Focal keeps the MY stack. */
static unsigned int xpp_focal_my_link_row;
#endif

/* OPEN MENU TO (MY MENU SETTINGS): where a MENU press opens the page. The
 * last position is the top-level tab and row (and MY MENU's row) the page
 * had when it closed; it is kept in RAM until the camera is switched off. */
#if defined(FM_SETTINGS_NAMED_DOCUMENTS) && defined(FM_MENU_my_menu)
#define XPP_FOCAL_OPEN_TO 1
static struct {
    unsigned int valid, tab, row, rail;
    unsigned int native; /* `row` counts in stock's tab, not in the grouped shooting list */
    unsigned int key;    /* its row key: the count moves when the mode shows or hides rows */
    unsigned int section; /* the rail tab of a grouped row */
    FM_MenuId my_row;
} xpp_focal_last;
/* This opening's first top-level placement is still to come. */
static unsigned int xpp_focal_open_fresh;
/* This opening placed the rows: it is a menu, not Q or an Fn picker. */
static unsigned int xpp_focal_menu_placed;
/* MY MENU's row for the shared tree to focus as it opens (menu_tree.c). */
FM_MenuId FM_XppFocal_openMyRow = FM_MENU_NONE;

/* The custom setting in use (0 is C1), or -1; the recipes mod knows it. */
extern int FM_Recipes_customSlot(void) __attribute__((weak));
extern bool FM_MyMenu_showSlot(int slot) __attribute__((weak));

static void xpp_focal_remember_position(void)
{
    struct FM_XppFocalSectionLevel level;
    unsigned int tab = FM_XppFocal_menuTab(), row = FM_XppFocal_menuFocus();
    int rail = FM_XppFocal_menuRailFocused();
    unsigned int native = 0;
    if (!xpp_focal_menu_placed || xpp_focal_q_mode || xpp_focal_qedit_mode) return;
    /* The last position belongs to the menu opened without a slot's own profile. */
    const struct FM_MyMenu *const my = FM_MyMenu_model();
    if (my && my->header.shown) return;
    if (xpp_focal_my_link_row) {
        tab = XPP_FOCAL_MENU_MY_TAB;
        row = xpp_focal_my_link_row - 1u;
        rail = 0;
    } else if (FM_XppFocal_menuSectionLevel(&level)) {
        tab = level.tab;
        row = level.tab_row;
        rail = 0;
        native = 1;
    }
    const unsigned int section = tab;
    if (!native && FM_XppFocal_menuGrouped() && tab < XPP_FOCAL_SHOOTING_TABS) {
        FM_XppFocal_menuResolveNative(&tab, &row);
        native = 1;
    }
    xpp_focal_last.my_row = FM_MENU_NONE;
    if (tab == XPP_FOCAL_MENU_MY_TAB) {
        const FM_MenuId my_row = Focalized_myMenuFocused();
        if (FM_Id_number(my_row) == FM_MENU_my_menu__rows) xpp_focal_last.my_row = my_row;
    }
    xpp_focal_last.tab = tab;
    xpp_focal_last.row = row;
    xpp_focal_last.rail = rail != 0;
    xpp_focal_last.native = native;
    xpp_focal_last.key = native ? FM_XppMenu_rowKey(tab, row) : 0u;
    xpp_focal_last.section = section;
    xpp_focal_last.valid = 1;
    /* The next opening can mount the tree before its placement runs, still on
     * this tab: seed MY MENU's row now. */
    FM_XppFocal_openMyRow = Focalized_myMenuOpenTarget() < 0 ? xpp_focal_last.my_row : FM_MENU_NONE;
}

/* The last row of stock's tab, found again by its key. A row that is gone leaves the rail on its tab. */
static void xpp_focal_place_last(void)
{
    const unsigned int tab = xpp_focal_last.tab, rows = FM_XppMenu_rowCount(tab);
    unsigned int row = 0;
    while (row < rows && FM_XppMenu_rowKey(tab, row) != xpp_focal_last.key) ++row;
    if (row < rows) FM_XppFocal_menuPlaceNative(tab, row);
    if (!xpp_focal_last.rail && row < rows) return;
    if (row < rows && FM_XppFocal_menuTab() == xpp_focal_last.section) (void)FM_XppFocal_menuFocusRail(1);
    else FM_XppFocal_menuSelectTab(xpp_focal_last.section);
}

/* Place the opening page as OPEN MENU TO asks. 0 leaves it to stock's cursor. */
static int xpp_focal_open_at(void)
{
    Focalized_myMenuConfigure();
    const int target = Focalized_myMenuOpenTarget();
    unsigned int tab;
    /* A custom setting's own MY MENU profile comes before OPEN MENU TO. */
    if (FM_MyMenu_showSlot && FM_Recipes_customSlot &&
        FM_MyMenu_showSlot(ui_mode == XPP_UI_MODE_SETUP_REC || ui_mode == XPP_UI_MODE_REC ? FM_Recipes_customSlot() : -1) &&
        XPP_FOCAL_MENU_MY_TAB < FM_XppFocal_menuTabCount()) {
        FM_XppFocal_openMyRow = FM_MENU_NONE;
        FM_XppFocal_menuOwnPlace(XPP_FOCAL_MENU_MY_TAB, 0, 0);
        return 1;
    }
    if (target >= 0) {
        FM_XppFocal_openMyRow = FM_MENU_NONE;
        tab = (unsigned int)target;
        if (tab >= FM_XppFocal_menuTabCount()) return 0;
        if (tab == XPP_FOCAL_MENU_MY_TAB) {
            FM_XppFocal_menuOwnPlace(tab, 0, 0);
        } else {
            FM_XppFocal_menuSelectTab(tab);
            (void)FM_XppFocal_menuFocusRail(0);
        }
    } else {
        if (!xpp_focal_last.valid || xpp_focal_last.tab >= FM_XppFocal_menuTabCount()) return 0;
        tab = xpp_focal_last.tab;
        if (xpp_focal_last.native) xpp_focal_place_last();
        else FM_XppFocal_menuOwnPlace(tab, xpp_focal_last.row, (int)xpp_focal_last.rail);
    }
    /* Stock's cursor stays where stock opened it; an activation steers it
     * beneath the page (a steer at the opening parks stock in a state whose
     * rail keys then reach stock as well). */
    return 1;
}
#endif

int FM_XppFocal_treePush(void *context, FM_MenuId page, FM_MenuId target, FM_MenuId *focused)
{
    (void)context;
    (void)page;
    target = xpp_focal_tree_bodyPage(target);
    if (target == FM_MENU_NONE) return 0;
    FM_MenuId path[XPP_FOCAL_TREE_PATH];
    const unsigned int depth = xpp_focal_tree_path(target, path);
#ifdef FM_MENU_my_menu
    const int from_my = FM_Id_number(page) == FM_MENU_my_menu__rows;
    unsigned int tab, row;
    if (from_my && FM_XppMenu_rowOf(depth ? path[0] : target, &tab, &row)) {
        const unsigned int origin = FM_XppFocal_menuFocus();
        xpp_focal_my_link_row = origin + 1;
        FM_XppFocal_menuPlaceNative(tab, row);
        const int opened = xpp_focal_tree_push(target, path, depth, focused);
        if (opened <= 0) {
            xpp_focal_my_link_row = 0;
            FM_XppFocal_menuOwnPlace(XPP_FOCAL_MENU_MY_TAB, origin, 0);
        }
        return opened;
    }
#endif
    if (!depth && !FM_XppFocal_menuOwnMode() && xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK) {
        xpp_focal_tree_waiting = target;
        return -1;
    }
    return xpp_focal_tree_push(target, path, depth, focused);
}

/* Close the native levels owned by the leaving page. */
void FM_XppFocal_treePop(void *context, FM_MenuId page, FM_MenuId target, unsigned int levels)
{
    (void)context;
    (void)page;
    if (levels && xpp_focal_pageOpen(xpp_focal_tree_bodyPage(target), 0)) {
        for (; levels && FM_XppFocal_menuSectionActive(); --levels)
            xpp_focal_own_section_back();
    }
    if (!FM_XppFocal_menuSectionActive()) xpp_focal_section_stock_tab = 0;
#ifdef FM_MENU_my_menu
    if (FM_Id_number(page) == FM_MENU_my_menu__rows && xpp_focal_my_link_row) {
        FM_XppFocal_menuOwnPlace(XPP_FOCAL_MENU_MY_TAB, xpp_focal_my_link_row - 1, 0);
        xpp_focal_my_link_row = 0;
        if (ui_mode == XPP_UI_MODE_SETUP_REC) xpp_focal_steer_tab();
    }
#endif
}

void FM_XppMenu_activateSection(const struct menu_table *table, unsigned int raw)
{
    const int row = FM_XppFocal_menuSectionVisible(table, raw);
    if (row < 0) return;
    xpp_focal_confirm_named(FM_XppMenu_readSectionRow(table, raw, &xpp_focal_confirm_row) ?
        &xpp_focal_confirm_row : 0);
    FM_XppFocal_tapRow((unsigned int)row);
}

#ifdef FM_MENU_my_menu
/* The MY MENU row whose pinned row is being activated, 0 for a row of its own tab. */
static struct {
    unsigned int place;
    FM_MenuId row;
} xpp_focal_my_return;
#endif

/* The activated row did its work without stock, perhaps on a screen of its own
 * (the recipe editor): a row pinned in MY MENU comes back there. */
void xpp_focal_menu_row_done(void)
{
#ifdef FM_MENU_my_menu
    /* The opener is forgotten once the tree is back: a later row is not MY MENU's. */
    if (!xpp_focal_my_return.place || xpp_focal_tree_opener == FM_MENU_NONE) return;
    FM_XppFocal_menuOwnPlace(XPP_FOCAL_MENU_MY_TAB, xpp_focal_my_return.place - 1u, 0);
#ifdef XPP_FOCAL_OPEN_TO
    FM_XppFocal_openMyRow = xpp_focal_my_return.row;
#endif
    xpp_focal_tree_opener = FM_MENU_NONE;
    xpp_focal_my_return.place = 0;
#endif
}

/* MYMENU.JSN is read from the SD card while the menu may already be open:
 * MY MENU's rows are gray and refuse OK until then. */
int xpp_focal_menu_rows_loaded(void)
{
#ifdef XPP_FOCAL_OPEN_TO
    static int laid_out;
    const int status = FM_MyMenu_loadStatus();
    if (status == laid_out) return 0;
    laid_out = status;
    return 1;
#else
    return 0;
#endif
}

/* The shared tree's row activation: place the X-T20 model on the row the
 * tree shows and run the handler the X-T20 screen runs for it, so sections,
 * editors, the live pickers, stock handoffs and mod pages stay body code. */
void FM_XppMenu_activate(unsigned int tab, unsigned int visible)
{
    if (xpp_focal_hidden || !xpp_focal_own_ready) return;
#ifdef FM_MENU_my_menu
    const int from_my = FM_XppFocal_menuTab() == XPP_FOCAL_MENU_MY_TAB;
    xpp_focal_my_return.place = from_my ? FM_XppFocal_menuFocus() + 1u : 0u;
    xpp_focal_my_return.row = from_my ? Focalized_myMenuFocused() : FM_MENU_NONE;
#endif
    xpp_focal_tree_opener = FM_XppMenu_rowId(tab, visible);
    FM_XppFocal_menuPlaceNative(tab, visible);
    xpp_focal_confirm_named(FM_XppMenu_rowRead(tab, visible, &xpp_focal_confirm_row) ?
        &xpp_focal_confirm_row : 0);
    const unsigned int mode = FM_XppMenu_tabKey(tab) == XPP_FOCAL_SETUP_TAB_KEY ?
        XPP_UI_MODE_SETUP_REC : XPP_UI_MODE_REC;
    if (ui_mode != mode) xpp_focal_steer_tab();
    FM_XppFocal_tapRow(FM_XppFocal_menuFocus());
}

int xpp_focal_menu_aspect_picker(enum xpp_focal_view view)
{
    return view == XPP_FOCAL_VIEW_TREE && FM_XppFocal_aspectPicker(Focalized_MenuStack_detail());
}

int xpp_focal_menu_effect_picker(enum xpp_focal_view view)
{
    return view == XPP_FOCAL_VIEW_TREE && FM_XppFocal_effectPicker(Focalized_MenuStack_detail());
}

void xpp_focal_menu_tree_screen(enum xpp_focal_view view)
{
/* A native screen can temporarily replace the tree during
 * a handoff. Keep the path and its focus until stock returns. EDIT/SAVE QUICK
 * MENU is one of them: unmounting the tree there closed BUTTON/DIAL SETTING,
 * and the pages opened after it only mirrored stock's lists. */
if (view == XPP_FOCAL_VIEW_TREE ||
    ((view == XPP_FOCAL_VIEW_STOCK || view == XPP_FOCAL_VIEW_MIRROR ||
      view == XPP_FOCAL_VIEW_REPORT || view == XPP_FOCAL_VIEW_Q_EDIT) &&
     menu_open && FM_XppFocal_menuSectionActive() &&
     Focalized_MenuStack_depth())) {
    unsigned int tab, row;
    if (view == XPP_FOCAL_VIEW_TREE && xpp_focal_tree_opener != FM_MENU_NONE && !FM_XppMenu_busy() &&
        !FM_XppFocal_treeHasOption() &&
        FM_XppMenu_rowOf(xpp_focal_tree_opener, &tab, &row)) {
        unsigned int at_tab = FM_XppFocal_menuTab(), at_row = FM_XppFocal_menuFocus();
        FM_XppFocal_menuResolveNative(&at_tab, &at_row);
        if (tab != at_tab || row != at_row) FM_XppFocal_menuPlaceNative(tab, row);
        xpp_focal_tree_opener = FM_MENU_NONE;
    }
    const unsigned int grouped_section =
#ifdef FM_MENU_my_menu
        !xpp_focal_my_link_row &&
#endif
        FM_XppFocal_menuGrouped() && FM_XppFocal_menuSectionActive() &&
        FM_XppFocal_menuTab() < XPP_FOCAL_SHOOTING_TABS;
    const unsigned int tree_key = (xpp_focal_tree_generation << 1) | (grouped_section ? 1u : 0u);
    FOCAL_KEYED(tree_key)
        FM_XppFocal_tree(xpp_focal_tree_close, 0, view != XPP_FOCAL_VIEW_TREE);
}
}

void xpp_focal_menu_mirror_screen(void)
{
    FM_XppFocal_treeMirror();
}

void xpp_focal_menu_options_screen(enum xpp_focal_view view)
{
if ((view == XPP_FOCAL_VIEW_TREE || view == XPP_FOCAL_VIEW_MIRROR) &&
    FM_XppFocal_treeHasOption())
    FM_XppFocal_treeOptions(view == XPP_FOCAL_VIEW_MIRROR ?
        FM_XppFocal_treeMirrorCell() : Focalized_MenuStack_focusedCell(),
        Focalized_MenuStack_navigation());
}

void xpp_focal_menu_opening(void)
{
#ifdef XPP_FOCAL_OPEN_TO
    xpp_focal_open_fresh = 1;
    xpp_focal_menu_placed = 0;
#endif
}

int xpp_focal_menu_place_opening(int route_running)
{
#ifdef XPP_FOCAL_OPEN_TO
    const int placed = xpp_focal_open_fresh && !route_running && xpp_focal_open_at();
    xpp_focal_open_fresh = 0;
    xpp_focal_menu_placed = 1;
    return placed;
#else
    (void)route_running;
    return 0;
#endif
}

void xpp_focal_menu_closing(void)
{
#ifdef XPP_FOCAL_OPEN_TO
    xpp_focal_remember_position();
    xpp_focal_menu_placed = 0;
    xpp_focal_open_fresh = 0;
#endif
    xpp_focal_tree_opener = FM_MENU_NONE;
    xpp_focal_tree_waiting = FM_MENU_NONE;
    xpp_focal_section_stock_tab = 0;
}

void xpp_focal_menu_section_park(const void *table)
{
    xpp_focal_section_stock_tab = table;
}

int xpp_focal_menu_parked(const void *table)
{
    return table == xpp_focal_section_stock_tab &&
        !(xpp_menu_route_running && xpp_menu_route_running());
}

int xpp_focal_menu_can_repeat(void)
{
    return xpp_focal_tree_active();
}

int xpp_focal_menu_repeat_step(struct Focal_Event *event)
{
    if (!xpp_focal_tree_active()) return 0;
    return FM_FocalHost_dispatchOnStep(event);
}

void xpp_focal_menu_section_done(void)
{
    /* The page leaves the shared stack, whose pop closes the section. */
    if (Focalized_MenuStack_depth() > 1) Focalized_MenuStack_requestBack();
    else xpp_focal_own_section_back();
}

void xpp_focal_menu_stock_arrived(void)
{
    const FM_MenuId page = xpp_focal_tree_waiting;
    unsigned int tab, row;
    xpp_focal_tree_waiting = FM_MENU_NONE;
    /* Moving off the row, or leaving the rows, took the press back. */
    if (page == FM_MENU_NONE || !xpp_focal_tree_active() || !FM_XppFocal_menuTopLevel() ||
        Focalized_MenuStack_depth() != 1 || FM_XppFocal_menuRailFocused() ||
        !FM_XppMenu_rowOf(page, &tab, &row) ||
        tab != FM_XppFocal_menuTab() || row != FM_XppFocal_menuFocus()) return;
    Focalized_MenuStack_requestOpen(page);
}

int xpp_focal_menu_key(struct Focal_Event *event, unsigned int phase)
{
#ifdef FM_MENU_my_menu
    if (xpp_focal_tree_active() && event->kind == FOCAL_KEY &&
        event->key != FOCALIZED_KEY_CAPTURE && event->key != FOCALIZED_KEY_PLAYBACK &&
        event->key != FOCALIZED_KEY_QUICK_MENU && event->key != FOCALIZED_KEY_QUICK_MENU_RELEASE) {
        if (phase == X70_MENU_KEY_PRESS && FM_FocalHost_dispatch(event))
            xpp_focal_dispatch_sound();
        return 1;
    }
#endif
    /* Q belongs to the page that uses it; elsewhere it stays unused. */
    if (xpp_focal_tree_active() && event->kind == FOCAL_KEY && event->key == FOCALIZED_KEY_QUICK_MENU &&
        phase == X70_MENU_KEY_PRESS && FM_FocalHost_dispatch(event)) {
        xpp_focal_input_sound();
        return 1;
    }
    if (xpp_focal_tree_active() && event->kind != FOCAL_KEY) {
        /* As in stock's menu, the front dial changes the tab, from the rows too,
         * and the rear dial steps the rows. On the rail both change it. */
        const int front = event->kind == FOCAL_MOVE && event->dial == FOCAL_DIAL_FRONT &&
            (event->direction == FOCAL_UP || event->direction == FOCAL_DOWN);
        const int rear = event->kind == FOCAL_ADJUST && event->amount && FM_XppFocal_menuRailFocused();
        if ((front || rear) && FM_XppFocal_menuTopLevel() && Focalized_MenuStack_depth() == 1) {
            const int back = front ? event->direction == FOCAL_UP : event->amount < 0;
            struct Focal_Event tab_event = *event;
            tab_event.kind = FOCAL_KEY;
            tab_event.key = back ? FOCALIZED_KEY_TAB_PREVIOUS : FOCALIZED_KEY_TAB_NEXT;
            tab_event.amount = front ? 1 : event->amount < 0 ? -event->amount : event->amount;
            if (FM_FocalHost_dispatch(&tab_event))
                xpp_focal_dispatch_sound();
            return 1;
        }
        const int grouped_rail = FM_XppFocal_menuGrouped() && FM_XppFocal_menuTopLevel() &&
            FM_XppFocal_menuRailFocused();
        if (FM_FocalHost_dispatch(event)) {
            if (grouped_rail && !FM_XppFocal_menuRailFocused()) xpp_focal_steer_now();
            xpp_focal_dispatch_sound();
        }
        return 1;
    }
    return 0;
}

int xpp_focal_menu_live_picker_focused(void)
{
    return xpp_focal_live_picker_focused();
}

int xpp_focal_menu_asset(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out)
{
    unsigned int icon;
    if (role == FOCAL_ASSET_TAB_CAMERA_1) {
        char title[FOCAL_TEXT_BYTES];
        if (!FM_XppFocal_menuTabTitle(0, title, sizeof title) ||
            (unsigned char)title[0] != 0xef) return 0;
        icon = 0xf000u | (((unsigned char)title[1] & 0x3fu) << 6) |
            ((unsigned char)title[2] & 0x3fu);
        *out = (struct Focal_ResolvedAsset){.id = icon, .kind = FOCAL_ASSET_KIND_GLYPH};
        return 1;
    }
    return 0;
}

/* Use the same stock section handoff as USER SETTING's original row. */
void xpp_focal_menu_open_my_setting(void)
{
    const struct menu_table *user;
    unsigned int raw;
    if (!FM_XppMenu_mySetting(&user, &raw)) return;
    const int tab = FM_XppMenu_tabOfKey(XPP_FOCAL_SETUP_TAB_KEY);
    if (tab < 0) return;
    const struct menu_table *setup = FM_XppStock_tabTable((unsigned int)tab);
    const unsigned int rows = FM_XppStock_rawRows(setup);
    for (unsigned int i = 0; i < rows; ++i) {
        if (setup->rows[i].child != (unsigned int)user) continue;
        const unsigned int opener = FM_XppStock_tabVisibleIndex((unsigned int)tab, i);
        if (opener == ~0u) return;
        FM_XppFocal_menuOwnPlace((unsigned int)tab, opener, 0);
        FM_MenuId focused;
        const FM_MenuId row = FM_XppMenu_rowId((unsigned int)tab, opener);
        if (FM_XppFocal_treePush(0, row, row, &focused) >= 0)
            FM_XppMenu_activateSection(user, raw);
        return;
    }
}
