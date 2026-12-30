/* On a body where Focal replaces every stock menu, each row and option the
 * row table leaves to stock still opens. Runs the body's own table through
 * the session's opening code (session_tree_x70_110.c). */
#include "../rows_x70_110.c"
#include "../session_tree_x70_110.c"
#include "focal_editor.h"
#include "frames.h"
#include "live_slider.h"
#include "menu_live_picker.h"
#include "utest.h"

#if !FOCALIZED_FOCAL_OWNED_CONTROLLERS
#error "This check is for bodies where Focal replaces every stock menu."
#endif

const unsigned char x70_menu_style_focalized_only = 1;

const struct Focal_Editor Focalized_Editor_dateTime_x70_110;
const struct Focal_Editor Focalized_timeDifferenceEditor_x70_110;
const struct Focal_Editor Focalized_intervalEditor_x70_110;
const struct Focal_Editor Focalized_instaxEditor_x70_110;
const struct Focalized_MenuLivePickerBody Focalized_filmPicker_x70_110;
const struct Focalized_MenuLivePickerBody Focalized_whiteBalancePicker_x70_110;
const struct Focalized_LiveSlider Focalized_brightnessSlider_x70_110;
const struct Focalized_LiveSlider Focalized_colorSlider_x70_110;
const struct Focalized_Frames Focalized_eraseFrame_x70_110;
const struct Focalized_Frames Focalized_eraseSelectedFrames_x70_110;
const struct Focalized_Frames Focalized_protectFrame_x70_110;
struct x70_menu_node ui_setup_menu_node, ui_shooting_menu_node;
const unsigned int ui_qfn_fn_buttons_node[1];

int Focalized_directRedEyeDetectable(void) { return 1; }

/* One row of one stock table, whose page a top-level menu lists. */
enum { ROW = 1, PAGE, TOP, ROOT };
static struct x70_menu_node page, leaf;
static struct x70_menu_child page_children[2], leaf_children[2];
static struct x70_menu_record page_records[2], leaf_records[2];

unsigned int stock_screen_session;
static enum Focalized_SessionState state;
static int exits, focus_areas, networks, custom_wbs;
static enum Focalized_AppExit exited;
static struct Focalized_MenuItem handed;

enum Focalized_SessionState Focalized_SessionState(void) { return state; }

static void app_exit(enum Focalized_AppExit how, const struct Focalized_MenuItem *item)
{
    ++exits;
    exited = how;
    if (item) handed = *item;
}
static void app_selected(const struct Focalized_MenuItem *item, unsigned int rail) { (void)item; (void)rail; }
const struct Focalized_AppDelegate Focalized_sessionAppDelegate = {.exit = app_exit, .selected = app_selected};

int FM_StockMenu_nativeRow(FM_MenuId id, const struct x70_menu_node **parent, unsigned int *raw)
{
    if (id != ROW) return 0;
    *parent = &page;
    *raw = 0;
    return 1;
}
FM_MenuId FM_StockMenu_id(const struct x70_menu_node *node) { return node == &page ? TOP : PAGE; }
const struct x70_menu_node *FM_StockMenu_node(FM_MenuId id) { (void)id; return 0; }
FM_MenuId FM_Menu_getParentId(FM_MenuId id) { return id == TOP ? ROOT : TOP; }
FM_MenuId FM_Menu_getRootId(void) { return ROOT; }
const struct x70_menu_item *FM_Projection_record(FM_MenuId id) { (void)id; return 0; }
int Focalized_resolveNode(FM_MenuId id, struct FM_MenuNode *out) { (void)id; (void)out; return 0; }
void FM_StockAction_setDisplay(const struct FM_StockDisplay *shown) { (void)shown; }
void Focalized_MenuStack_requestBack(void) {}
void Focalized_MenuStack_requestOpen(FM_MenuId row) { (void)row; }
int x70_menu_node_row(const struct x70_menu_node *node, unsigned int at, struct x70_menu_row *row)
{
    (void)node; (void)at; (void)row;
    return -1;
}
int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{
    (void)node; (void)key;
    return -1;
}
int Focalized_stockTableHasKey(const struct x70_menu_node *node, uint32_t key)
{
    return node && node->children_18 && (uint32_t)node->children_18[0].key == key;
}
const struct x70_menu_node *Focalized_stockMenuNode(void) { return 0; }
unsigned int Focalized_stockMenuRow(void) { return 0; }
unsigned int Focalized_stockMenuDepth(void) { return 0; }
void Focalized_sessionStockOpen(enum Focalized_DirectOpening opening) { (void)opening; }
int Focalized_focusAreaBegin(void) { return ++focus_areas; }
int Focalized_networkOperationBegin(enum Focalized_DirectOpening opening) { (void)opening; return ++networks; }
int Focalized_customWbBegin(uint32_t key) { (void)key; return ++custom_wbs; }

/* The stock row that `declared` describes. */
static void lay_out(const struct Focalized_RowDeclaration *declared)
{
    const int named_by_node = declared->key < 0 || declared->of_node;
    leaf = (struct x70_menu_node){.id_8 = named_by_node ? (int)declared->setting : 0};
    page = (struct x70_menu_node){.id_8 = named_by_node ? 0 : (int)declared->setting,
        .children_18 = page_children, .records_1c = page_records};
    page_children[0] = (struct x70_menu_child){declared->key < 0 ? 7 : declared->key, &leaf};
    page_children[1] = (struct x70_menu_child){(int)X70_MENU_CHILD_END_KEY, 0};
    exits = focus_areas = networks = custom_wbs = 0;
}

UTEST(stock_rows, every_row_left_to_stock_opens)
{
    unsigned int handoffs = 0;
    for (unsigned int i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        const struct Focalized_RowDeclaration *declared = &rows[i];
        if (declared->behavior != FOCALIZED_ROW_STOCK_FLOW ||
            declared->flags & FOCALIZED_ROW_CUSTOM_WB) continue;
        lay_out(declared);
        ASSERT_TRUE(Focalized_RowDeclaration_x70_110(&page, &leaf, page_children[0].key) == declared);
        EXPECT_NE_MSG(0, Focalized_sessionShowStockScreen(ROW), "a row asks for a stock screen the build refuses");
        if (declared->direct_opening != FOCALIZED_DIRECT_OPENING_NONE) {
            EXPECT_EQ(1, focus_areas + networks + exits);
            continue;
        }
        ++handoffs;
        ASSERT_EQ(1, exits);
        EXPECT_EQ(FOCALIZED_APP_EXIT_HANDOFF, exited);
        EXPECT_TRUE(handed.stock_parent == &page && handed.stock_node == &leaf);
        EXPECT_EQ(FOCAL_ITEM_HANDOFF, handed.kind);
    }
    EXPECT_NE(0u, handoffs);
}

/* A row with no declaration can be stock's own screen too. */
UTEST(stock_rows, an_undeclared_stock_screen_opens)
{
    lay_out(&(struct Focalized_RowDeclaration){.setting = 0xffff, .key = -1});
    EXPECT_NE(0, Focalized_sessionShowStockScreen(ROW));
    EXPECT_EQ(FOCALIZED_APP_EXIT_HANDOFF, exited);
    EXPECT_EQ(1, exits);
}

/* An option left to stock (CUSTOM WHITE BALANCE) opens from its picker. */
UTEST(stock_rows, every_option_left_to_stock_opens)
{
    for (unsigned int i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        const struct Focalized_RowDeclaration *declared = &rows[i];
        if (!(declared->flags & FOCALIZED_ROW_CUSTOM_WB)) continue;
        lay_out(declared);
        leaf = (struct x70_menu_node){.id_8 = (int)declared->setting,
            .children_18 = leaf_children, .records_1c = leaf_records};
        leaf_children[0] = (struct x70_menu_child){declared->key, 0};
        leaf_children[1] = (struct x70_menu_child){(int)X70_MENU_CHILD_END_KEY, 0};
        EXPECT_NE(0, Focalized_sessionShowStockOption(ROW, (uint32_t)declared->key));
        EXPECT_EQ(1, custom_wbs);
    }
}

/* Stock's menu may open for such a row, and stay while the session stands on
 * it. No other session lets stock's menu open. */
UTEST(stock_rows, stocks_menu_opens_only_for_a_row)
{
    static const struct { enum Focalized_SessionState state; unsigned int own_screen; int uses; } cases[] = {
        {FOCALIZED_SESSION_CLOSED, 0, 0}, {FOCALIZED_SESSION_OPENING, 1, 0},
        {FOCALIZED_SESSION_OPEN, 1, 0}, {FOCALIZED_SESSION_HANDING_OFF, 1, 1},
        {FOCALIZED_SESSION_HANDING_OFF, 0, 1}, {FOCALIZED_SESSION_RETURNING, 0, 1},
        {FOCALIZED_SESSION_OPEN, 0, 1}, {FOCALIZED_SESSION_CLOSING, 0, 0},
    };
    for (unsigned int i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        state = cases[i].state;
        stock_screen_session = cases[i].own_screen;
        EXPECT_EQ(cases[i].uses, Focalized_sessionUsesStockMenu());
    }
}

UTEST_MAIN();
