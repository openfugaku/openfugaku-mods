/* X70 1.10: where the session, which follows stock's menu, meets the menu
 * tree: stock taking its display back for a screen it draws itself. */
#include "session_internal.h"
#include "session_platform.h"
#include "root.h"
#include "MenuStack.h"
#include "custom_wb.h"
#include "network_operation.h"
#include "focus_area.h"
#include "fm_action.h"
#include "fm_mod_menu.h"
#include "fm_menu_declarations.h"

#include "fm_event.h"
#include "fm_projection.h"
#include "fm_stock_action.h"
#include "fm_stock_menu_native.h"
#include "rows_x70_110.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"

#ifdef FM_MENU_my_menu
#include "my_menu_views.h"
#include "input_profile.h"

static const struct Focalized_MyMenuControl myMenuControls[] = {
    {"af_ae_lock_button", "AF/AE-L", FOCALIZED_KEY_AF_AE_LOCK},
    {"wifi_button", "Wi-Fi", FOCALIZED_KEY_TOP_FN},
};

const char *FM_MyMenu_defaultPinShortcut(void) { return myMenuControls[0].name; }

static const struct Focalized_MyMenuBody myMenuBody = {
    .controls = myMenuControls,
    .control_count = sizeof myMenuControls / sizeof myMenuControls[0],
    .show_pin_control_in_feedback = true,
    .icon = Focalized_myMenuProfileGlyph,
};

const struct Focalized_MyMenuBody *Focalized_sessionMyMenuBody(void)
{
    return &myMenuBody;
}

const struct FM_ModMenuRootPage *FM_ModMenu_rootPages(unsigned int *count)
{
    static const struct FM_ModMenuRootPage pages[] = {
        {FM_MENU_my_menu, FM_STOCK_MENU_PLACE_MY_MENU, FM_STOCK_MENU_PLACE_COUNT},
    };
    *count = sizeof pages / sizeof pages[0];
    return pages;
}
#endif
extern const unsigned char x70_menu_style_focalized_only __attribute__((weak));

#define STOCK_KEY_BACK 9u
#define SCREEN_DEPTH 10 /* the session's limit on a handoff's depth */
#define STOCK_TABLE_LIMIT 1000u

/* One of the menus the tree lists under its root. */
int Focalized_topLevelMenu(const struct x70_menu_node *node)
{
    return FM_Menu_getParentId(FM_StockMenu_id(node)) == FM_Menu_getRootId();
}

/* A declared row that the build wrote into one of stock's tables
 * (lib/menu-tree/exr2): the page that lists it and its place there. */
static int Focalized_projectedRow(FM_MenuId row, const struct x70_menu_node **parent,
                                  unsigned int *raw)
{
    const struct x70_menu_item *record = FM_Projection_record(row);
    const struct x70_menu_node *page = record ? record->parent : 0;
    const struct x70_menu_child *child;
    unsigned int index = 0;
    while (x70_menu_child_next(page, &index, &child, 0)) {
        if (child->key == record->key) {
            *parent = page;
            *raw = index - 1;
            return 1;
        }
    }
    return 0;
}

/* An arrangement link only exists in the Focalized menu. Stock must use
 * the target's native row. Keep identities that already own a stock row. */
static FM_MenuId Focalized_stockTarget(FM_MenuId row)
{
    const unsigned int number = FM_Id_number(row);
    struct FM_MenuNode target;
    if (number < FM_ID_MOD_FIRST || number > FM_ID_MOD_LAST ||
        FM_Projection_record(row)) return row;
    return Focalized_resolveNode(row, &target) ? target.id : row;
}

/* A row of the menu tree as the session locates it in stock's menus, with
 * the rows that open each page above it, outermost first. 0 when it is not
 * a row of stock's tables. */
static int Focalized_stockRowItem(FM_MenuId row, struct Focalized_MenuItem *item,
                                  struct Focalized_NativeParent *parents)
{
    const struct x70_menu_node *parent, *page;
    unsigned int raw, depth = 0;
    if (!FM_StockMenu_nativeRow(row, &parent, &raw) && !Focalized_projectedRow(row, &parent, &raw))
        return 0;
    *item = (struct Focalized_MenuItem){
        .stock_parent = parent, .stock_node = parent->children_18[raw].node,
        .key = (unsigned int)parent->children_18[raw].key, .native_parents = parents,
    };
    /* Stock records one parent in each table: the page's own opening row.
     * The rows above a top-level menu are not ones the menu opens. */
    for (page = parent; page->parent_14 && !Focalized_topLevelMenu(page) && depth < SCREEN_DEPTH;
         page = page->parent_14)
        ++depth;
    if (page->parent_14 && !Focalized_topLevelMenu(page)) return 0;
    item->native_parent_count = depth;
    for (page = parent; depth; page = page->parent_14) {
        const struct x70_menu_node *above = page->parent_14;
        const struct x70_menu_child *child;
        unsigned int index = 0;
        do {
            if (!x70_menu_child_next(above, &index, &child, 0)) return 0;
        } while (child->node != page);
        parents[--depth] = (struct Focalized_NativeParent){
            above, page, (unsigned int)child->key};
    }
    return 1;
}

/* A row's stock screen opens through stock's menu, which the session then
 * stands on until it closes. */
int Focalized_sessionUsesStockMenu(void)
{
    const enum Focalized_SessionState state = Focalized_SessionState();
    return state == FOCALIZED_SESSION_HANDING_OFF ||
        (!stock_screen_session &&
         (state == FOCALIZED_SESSION_RETURNING || state == FOCALIZED_SESSION_OPEN));
}

static struct Focalized_MenuItem screen;
static struct Focalized_NativeParent screen_parents[SCREEN_DEPTH];

int Focalized_sessionShowStockScreen(uint32_t row)
{
    row = Focalized_stockTarget(row);
    const struct x70_menu_node *parent = 0;
    const struct Focalized_RowDeclaration *declaration = 0;
    unsigned int raw;
    if (FM_StockMenu_nativeRow(row, &parent, &raw) && parent && parent->children_18)
        declaration = Focalized_RowDeclaration_x70_110(parent,
            parent->children_18[raw].node, parent->children_18[raw].key);
    if (declaration && declaration->direct_opening != FOCALIZED_DIRECT_OPENING_NONE) {
        if (declaration->direct_opening == FOCALIZED_DIRECT_OPENING_FOCUS_AREA &&
            Focalized_focusAreaBegin) return Focalized_focusAreaBegin();
        if (Focalized_networkOperationBegin &&
            (declaration->direct_opening == FOCALIZED_DIRECT_OPENING_WIRELESS ||
             declaration->direct_opening == FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK ||
             declaration->direct_opening == FOCALIZED_DIRECT_OPENING_INSTAX ||
             Focalized_directPcSetup(declaration->direct_opening)))
            return Focalized_networkOperationBegin(declaration->direct_opening);
        /* GL keeps its last frame until the session submits the request
         * from the camera mode this operation expects. */
        Focalized_sessionStockOpen(declaration->direct_opening);
        Focalized_sessionAppDelegate.exit(FOCALIZED_APP_EXIT_DISMISS, 0);
        return 1;
    }
    if (!Focalized_stockRowItem(row, &screen, screen_parents)) return 0;
    screen.kind = FOCAL_ITEM_HANDOFF;
    Focalized_sessionAppDelegate.exit(FOCALIZED_APP_EXIT_HANDOFF, &screen);
    return 1;
}

/* A direct Custom WB session keeps FocalUI on the display even when the
 * camera also supports the stock menu style. Other options may hand off. */
int Focalized_sessionShowStockOption(uint32_t row, uint32_t key)
{
    row = Focalized_stockTarget(row);
    struct Focalized_NativeParent parents[SCREEN_DEPTH];
    struct Focalized_MenuItem item;
    const struct x70_menu_child *child = 0, *at;
    const struct x70_menu_record *record;
    const struct x70_menu_node *page, *table;
    unsigned int count, rowkey, position = 0;
    if (!Focalized_stockRowItem(row, &item, parents) || item.native_parent_count >= SCREEN_DEPTH)
        return 0;
    if (!item.stock_node || !Focalized_stockTableHasKey(item.stock_node, key)) return 0;
    /* The option's own entry names the screen it opens. */
    while (x70_menu_child_next(item.stock_node, &position, &at, &record))
        if ((uint32_t)at->key == key) { child = at; break; }
    if (!child) return 0;
    const struct Focalized_RowDeclaration *declaration =
        Focalized_RowDeclaration_x70_110(item.stock_node, child->node, (int)key);
    if (declaration && (declaration->flags & FOCALIZED_ROW_CUSTOM_WB))
        return Focalized_customWbBegin && Focalized_customWbBegin(key);
    if (&x70_menu_style_focalized_only) return 0;
    /* The option row stock's cursor lands on: the value's option table,
     * reached through the row that opens it. */
    page = item.stock_parent;
    table = item.stock_node;
    rowkey = item.key;
    count = item.native_parent_count;
    parents[count++] = (struct Focalized_NativeParent){page, table, rowkey};
    item = (struct Focalized_MenuItem){.kind = FOCAL_ITEM_HANDOFF, .stock_parent = table,
        .stock_node = child->node, .key = key, .native_parents = parents,
        .native_parent_count = count};
    Focalized_sessionAppDelegate.exit(FOCALIZED_APP_EXIT_HANDOFF, &item);
    return 1;
}

/* The rail's page: stock lands on a selectable row, then ASCENDs to the
 * rail. */
static int Focalized_stockRailItem(const struct x70_menu_node *page,
                                   struct Focalized_MenuItem *item,
                                   struct Focalized_NativeParent *parents)
{
    struct x70_menu_row row;
    unsigned int raw = 0, index;
    int found = 0;
    if (!page || !page->children_18) return 0;
    /* Stock lands on a row its menu can select, then ASCENDs to the rail. */
    for (index = 0; index < STOCK_TABLE_LIMIT && x70_menu_node_row(page, index, &row) == 0;
         ++index)
        if (row.status < 2) {
            raw = row.raw;
            found = 1;
            break;
        }
    if (!found && Focalized_stockChildIsEnd_x70_110(&page->children_18[raw])) return 0;
    *item = (struct Focalized_MenuItem){
        .stock_parent = page, .stock_node = page->children_18[raw].node,
        .key = (unsigned int)page->children_18[raw].key, .native_parents = parents,
        .native_parent_count = 0,
    };
    return 1;
}

void Focalized_sessionStockSelect(uint32_t row, uint32_t option, int rail)
{
    row = Focalized_stockTarget(row);
    struct Focalized_MenuItem item;
    struct Focalized_NativeParent parents[SCREEN_DEPTH];
    if (rail) {
        /* The row focus left, or the page it opens: stock returns to the
         * rail above that row. */
        if (Focalized_stockRowItem(row, &item, parents)) {
            Focalized_sessionAppDelegate.selected(&item, 1);
            return;
        }
        const struct x70_menu_node *page = row == FM_MENU_NONE ? 0 : FM_StockMenu_node(row);
        if (!page) {
            /* The chosen page of the rail stock's own cursor is on. */
            const struct x70_menu_node *node = Focalized_stockMenuNode();
            const unsigned int at = Focalized_stockMenuRow();
            if (Focalized_stockMenuDepth() == 1 && node && node->children_18 &&
                at < STOCK_TABLE_LIMIT && node->children_18[at].node)
                page = node->children_18[at].node;
        }
        if (page && Focalized_stockRailItem(page, &item, parents)) {
            Focalized_sessionAppDelegate.selected(&item, 1);
            return;
        }
        return;
    }
    /* The session copies what it keeps. */
    if (!Focalized_stockRowItem(row, &item, parents)) return;
    if (!FM_Projection_record(row) && option != FM_ACTION_NONE &&
        Focalized_stockTableHasKey(item.stock_node, option) &&
        item.native_parent_count < SCREEN_DEPTH) {
        /* The option row stock's cursor lands on: the value's option table,
         * reached through the row that opens it. */
        const struct x70_menu_node *page = item.stock_parent;
        const struct x70_menu_node *table = item.stock_node;
        const unsigned int key = item.key;
        unsigned int count = item.native_parent_count;
        parents[count++] = (struct Focalized_NativeParent){page, table, key};
        item = (struct Focalized_MenuItem){
            .stock_parent = table, .key = option, .native_parents = parents,
            .native_parent_count = count,
        };
        Focalized_sessionAppDelegate.selected(&item, 0);
        return;
    }
    Focalized_sessionAppDelegate.selected(&item, 0);
}

static void Focalized_stockMenuClosed(void)
{
    Focalized_sessionAppDelegate.exit(FOCALIZED_APP_EXIT_STOCK_CLOSES, 0);
}

/* A command's row asks for a stock key: BACK leaves its page. */
static void Focalized_stockKey(unsigned int key)
{
    if (key == STOCK_KEY_BACK) Focalized_MenuStack_requestBack();
}

/* A check box's row asks for the page it opens instead of changing. */
static void Focalized_stockOpen(FM_MenuId row)
{
    Focalized_MenuStack_requestOpen(row);
}

static const struct FM_StockDisplay display = {
    Focalized_stockMenuClosed, Focalized_stockKey, Focalized_stockOpen};

static void Focalized_registerStockDisplay(void) { FM_StockAction_setDisplay(&display); }
FM_ON(FM_BootScreenOn, Focalized_registerStockDisplay);
