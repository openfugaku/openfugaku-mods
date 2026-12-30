#include <string.h>
/* The mod menu provider around a fake stock provider, with the tables the
 * build would write for these declarations:
 *
 *     FM_MENU(x, INFO("X", xText));                  attached AFTER(screen_setup)
 *     FM_MENU(y, PAGE("Y", INFO(one, "ONE", oneText),
 *         LINK(x, STATUS(linkStatus), ICON(totalIcon)),
 *         LINK(shadow_tone)));                           IN(setup)
 *     FM_MENU(z, INFO("Z", xText));                  IN(playback), IN(setup)
 *     FM_MENU(files, PAGE("FILES", ENTER(filesEnter), DETAIL_VIEW(Grid),
 *         ROWS(fileCount, fileNode, fileItem, fileParent),
 *         INFO(total, "TOTAL", oneText, STATUS(totalStatus))));     IN(screen_setup)
 *     FM_MENU(body_row, PAGE("BODY", ENTER(bodyEnter), LEAVE(bodyLeave)));
 *                                                       IN(playback)
 *     FM_MENU(substitute, INFO("SUBSTITUTE", xText));   REPLACE(image_size)
 *     FM_MENU(empty, PAGE("EMPTY"));                    IN(playback)
 *
 * Y runs its own functions on entering and leaving; FILES names only an
 * enter function. BODY is listed through a body page, so its functions run
 * around that page. SUBSTITUTE takes the place of the stock row anchored
 * IMAGE SIZE.
 *
 * The stock SET-UP page holds A, the anchored value row, SCREEN SET-UP, C
 * and the anchored IMAGE SIZE row. The body has no playback menu, so Z lands
 * at its second place. */
#include "conformance.h"
#include "fake_providers.h"
#include "fm_menu_declare.h"
#include "fm_mod_menu.h"
#include "utest.h"

enum { ROOT = 1, A = 10, C = 12, BODY_PAGE = 40, E1 = 41, E2 = 42 };
#define SETUP FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP)
#define SCREEN FM_Menu_placeId(FM_STOCK_MENU_PLACE_SCREEN_SETUP)
#define VALUE_ROW FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHADOW_TONE)
#define REPLACED_ROW FM_Menu_placeId(FM_STOCK_MENU_PLACE_IMAGE_SIZE)
#define MOD(index) FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + (index)), 0)
enum { X, Y, Z, FILES, ONE, LINK_TO_X, LINK_TO_VALUE_ROW, FILE_ROWS, TOTAL, W, BODY,
       SUBSTITUTE, EMPTY, ACTION_ROW, OWN_ACTION_ROW, LINK_TO_ABSENT_ROW,
       LINK_TO_REPLACED_ROW, SECOND_SUBSTITUTE };
#define FILE(item) FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + FILE_ROWS), (item))

static void xText(struct FM_Text *out) { FM_Fake_text(out, "x value"); }
static void oneText(struct FM_Text *out) { FM_Fake_text(out, "1"); }

/* FILES holds a file (7) and a folder (9); the folder holds one file (11). */
static int fileCount(uint32_t parent) { return parent == 0 ? 2 : parent == 9 ? 1 : 0; }
static uint32_t fileItem(uint32_t parent, int index) { return parent == 9 ? 11 : index ? 9 : 7; }
static uint32_t fileParent(uint32_t item) { return item == 11 ? 9 : 0; }
/* Stands for the build's FM_ACTION_delete_file. */
#define DELETE_ACTION FM_Id_make(FM_ID_MOD_FIRST + 40, 0)
static void fileNode(uint32_t item, struct FM_MenuNode *out)
{
    out->kind = item == 9 ? FM_MenuKind_PAGE : item == 11 ? FM_MenuKind_COMMAND :
        FM_MenuKind_INFO;
    FM_Fake_text(&out->label, item == 7 ? "a.txt" : item == 9 ? "folder" : "b.txt");
    /* The file in the folder runs a declared action, named as it is declared. */
    if (item == 11) out->action = DELETE_ACTION;
}
static enum FM_MenuStatus totalNow;
static enum FM_MenuStatus totalStatus(void) { return totalNow; }

static unsigned int hiddenFeature;
static int linkStatusCalls;
static enum FM_MenuStatus linkNow;
static enum FM_MenuStatus linkStatus(void) { ++linkStatusCalls; return linkNow; }

const uint32_t FM_modMenuFeatureKeys[] = {0x10001u};
int fm_feature_hidden(unsigned int key) { return key == hiddenFeature; }
static FM_MenuId hiddenRoot;
int FM_ModMenu_rootShown(FM_MenuId root) { return root != hiddenRoot; }

/* What the declared pages run, and what the body page had done when they
 * ran: entered after it, left before it. */
static struct FM_FakeMenuProvider stock;
static int bodyEntered, bodyLeft, filesEntered, filesLeft;
static int yEntered, yLeft;
static int bodyEnterSawStock, bodyLeaveSawStock;
static void bodyEnter(void) { ++bodyEntered; bodyEnterSawStock = stock.enter_count; }
static void bodyLeave(void) { ++bodyLeft; bodyLeaveSawStock = stock.leave_count; }
static void filesEnter(void) { ++filesEntered; }
static void totalIcon(struct FM_Icon *out) { out->kind = FM_IconKind_GLYPH; out->value = 0x21u; }
static void yEnter(void) { ++yEntered; }
static void yLeave(void) { ++yLeft; }
static void Cell(const struct FM_MenuView *view) { (void)view; }
static void Grid(const struct FM_MenuView *view) { (void)view; }
FM_MENU_VIEW(Cell);
FM_MENU_VIEW(Grid);

const struct FM_ModMenuNode FM_modMenuNodes[] = {
    [X] = {"X", 0, 0, 0, 0, FM_MenuKind_INFO},
    [Y] = {"Y", 0, FM_ID_MOD_FIRST + ONE, 0, 3, FM_MenuKind_PAGE},
    [Z] = {"Z", 0, 0, 0, 0, FM_MenuKind_INFO},
    [FILES] = {"FILES", 0, FM_ID_MOD_FIRST + FILE_ROWS, 0, 2, FM_MenuKind_PAGE},
    [ONE] = {"ONE", FM_ID_MOD_FIRST + Y, 0, 0, 0, FM_MenuKind_INFO},
    [LINK_TO_X] = {0, FM_ID_MOD_FIRST + Y, 0, FM_ID_MOD_FIRST + X, 0, FM_MenuKind_LINK},
    /* A link to a stock row: its target is the anchor's id. */
    [LINK_TO_VALUE_ROW] = {0, FM_ID_MOD_FIRST + Y, 0, FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_SHADOW_TONE - 1u,
                           0, FM_MenuKind_LINK},
    [FILE_ROWS] = {0, FM_ID_MOD_FIRST + FILES, 0, 0, 0, FM_MOD_MENU_ROWS},
    [TOTAL] = {"TOTAL", FM_ID_MOD_FIRST + FILES, 0, 0, 0, FM_MenuKind_INFO},
    [W] = {"W", 0, 0, 0, 0, FM_MenuKind_INFO},
    [BODY] = {"BODY", 0, 0, 0, 0, FM_MenuKind_PAGE},
    [SUBSTITUTE] = {"SUBSTITUTE", 0, 0, 0, 0, FM_MenuKind_INFO},
    [SECOND_SUBSTITUTE] = {"SECOND", 0, 0, 0, 0, FM_MenuKind_INFO},
    [EMPTY] = {"EMPTY", 0, 0, 0, 0, FM_MenuKind_PAGE},
    [ACTION_ROW] = {0, 0, 0, FM_ID_MOD_FIRST + 40, 0, FM_MenuKind_COMMAND},
    [OWN_ACTION_ROW] = {0, 0, 0, FM_ID_MOD_FIRST + 40, 0, FM_MenuKind_COMMAND},
    /* An interface link to a stock row this body's tables lack. */
    [LINK_TO_ABSENT_ROW] = {0, 0, 0, FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_TOUCH_SCREEN_MODE - 1u,
                            0, FM_MenuKind_LINK},
    /* An interface link to the stock row SUBSTITUTE replaced. */
    [LINK_TO_REPLACED_ROW] = {0, 0, 0, FM_ID_ANCHOR_FIRST + FM_STOCK_MENU_PLACE_IMAGE_SIZE - 1u,
                              0, FM_MenuKind_LINK},
};
const uint16_t FM_modMenuNodeCount = 18;

/* The label the language pack gives page Y, as lib/actions' fm_text_pack.c
 * answers it, while `translating`. */
static int translating;
const char *FM_ModMenu_label(unsigned int index)
{
    return translating && index == Y ? "\351\241\265" : 0;
}
/* Runtime text, as lib/actions answers it while `translating`: X's value. */
void FM_Text_translateRuntime(struct FM_Text *text)
{
    if (translating && !strcmp(text->utf8, "x value")) strcpy(text->utf8, "\345\200\274");
}
const struct FM_ModMenuAttachment FM_modMenuAttachments[] = {
    {FM_ID_MOD_FIRST + X, FM_STOCK_MENU_PLACE_SCREEN_SETUP, FM_MOD_MENU_AFTER},
    {FM_ID_MOD_FIRST + Y, FM_STOCK_MENU_PLACE_SETUP, FM_MOD_MENU_IN},
    {FM_ID_MOD_FIRST + Z, FM_STOCK_MENU_PLACE_PLAYBACK, FM_MOD_MENU_IN},
    {FM_ID_MOD_FIRST + Z, FM_STOCK_MENU_PLACE_SETUP, FM_MOD_MENU_IN},
    {FM_ID_MOD_FIRST + FILES, FM_STOCK_MENU_PLACE_SCREEN_SETUP, FM_MOD_MENU_IN},
    {FM_ID_MOD_FIRST + W, FM_STOCK_MENU_PLACE_SHADOW_TONE, FM_MOD_MENU_AFTER},
    {FM_ID_MOD_FIRST + BODY, FM_STOCK_MENU_PLACE_PLAYBACK, FM_MOD_MENU_IN},
    {FM_ID_MOD_FIRST + SUBSTITUTE, FM_STOCK_MENU_PLACE_IMAGE_SIZE, FM_MOD_MENU_REPLACE},
    {FM_ID_MOD_FIRST + SECOND_SUBSTITUTE, FM_STOCK_MENU_PLACE_IMAGE_SIZE, FM_MOD_MENU_REPLACE},
    {FM_ID_MOD_FIRST + EMPTY, FM_STOCK_MENU_PLACE_PLAYBACK, FM_MOD_MENU_IN},
};
const uint16_t FM_modMenuAttachmentCount = 10;
const struct FM_ModMenuText FM_modMenuTexts[] = {
    {FM_ID_MOD_FIRST + X, xText}, {FM_ID_MOD_FIRST + Z, xText}, {FM_ID_MOD_FIRST + ONE, oneText},
    {FM_ID_MOD_FIRST + TOTAL, oneText},
    {FM_ID_MOD_FIRST + W, xText},
    {FM_ID_MOD_FIRST + SUBSTITUTE, xText},
};
const uint16_t FM_modMenuTextCount = 6;
const struct FM_ModMenuRows FM_modMenuRows[] = {
    {FM_ID_MOD_FIRST + FILE_ROWS, fileCount, fileNode, fileItem, fileParent},
};
const uint16_t FM_modMenuRowsCount = 1;
/* In node order, as the build writes every node table. */
const struct FM_ModMenuHooks FM_modMenuHooks[] = {
    {FM_ID_MOD_FIRST + Y, 0, 0, yEnter, yLeave, 0},
    {FM_ID_MOD_FIRST + FILES, 0, 0, filesEnter, 0, 0},
    {FM_ID_MOD_FIRST + LINK_TO_X, 1, linkStatus, 0, 0, totalIcon},
    {FM_ID_MOD_FIRST + TOTAL, 0, totalStatus, 0, 0, totalIcon},
    {FM_ID_MOD_FIRST + BODY, 0, 0, bodyEnter, bodyLeave, 0},
    {FM_ID_MOD_FIRST + OWN_ACTION_ROW, 0, 0, 0, 0, totalIcon},
};
const uint16_t FM_modMenuHookCount = 6;
const struct FM_ModMenuViews FM_modMenuViews[] = {
    {FM_ID_MOD_FIRST + X, 1, 0}, {FM_ID_MOD_FIRST + FILES, 0, 2},
};
const uint16_t FM_modMenuViewsCount = 2;
FM_MenuViewFunction *const *const FM_menuViews[] = {&FM_view_Cell, &FM_view_Grid};
const uint16_t FM_menuViewCount = 2;

/* The body page that lists what stock holds under the declared BODY page. */
FM_MenuId FM_ModMenu_bodyPage(FM_MenuId page)
{
    return page == MOD(BODY) ? BODY_PAGE : FM_MENU_NONE;
}

/* The body's row for page Y, where its rows keep ids of their own. */
static int rowOfY;
int FM_ModMenu_bodyRow(FM_MenuId parent, FM_MenuId root)
{
    return parent == SETUP && root == MOD(Y) ? rowOfY : -1;
}

/* The body's record for page Y carries row artwork; so does TOTAL's, which
 * its own icon function overrides. */
void FM_ModMenu_bodyIcon(FM_MenuId node, struct FM_Icon *out)
{
    if (node != MOD(Y) && node != MOD(TOTAL)) return;
    out->kind = FM_IconKind_ARTWORK;
    out->value = 0x4242u;
}

static struct FM_FakeNode *setup;

static struct FM_FakeNode *add(FM_MenuId id, FM_MenuId parent, enum FM_MenuKind kind)
{
    struct FM_FakeNode *node = FM_FakeMenuProvider_add(&stock, id, parent);
    node->node.kind = kind;
    return node;
}

static void boot(void)
{
    const FM_MenuId tops[] = {SETUP};
    const FM_MenuId rows[] = {A, VALUE_ROW, SCREEN, C, REPLACED_ROW};
    FM_Menu_leave(ROOT);
    bodyEntered = bodyLeft = filesEntered = filesLeft = 0;
    yEntered = yLeft = 0;
    bodyEnterSawStock = bodyLeaveSawStock = -1;
    FM_FakeMenuProvider_init(&stock);
    FM_FakeMenuProvider_setChildren(&stock, add(ROOT, FM_MENU_NONE, FM_MenuKind_PAGE), tops, 1);
    setup = add(SETUP, ROOT, FM_MenuKind_PAGE);
    FM_FakeMenuProvider_setChildren(&stock, setup, rows, 5);
    add(A, SETUP, FM_MenuKind_INFO);
    add(VALUE_ROW, SETUP, FM_MenuKind_VALUE)->node.action = FM_Id_make(500, 1);
    add(SCREEN, SETUP, FM_MenuKind_PAGE);
    add(C, SETUP, FM_MenuKind_INFO);
    add(REPLACED_ROW, SETUP, FM_MenuKind_VALUE)->node.action = FM_Id_make(501, 1);
    {
        const FM_MenuId rows[] = {E1, E2};
        FM_FakeMenuProvider_setChildren(&stock, add(BODY_PAGE, ROOT, FM_MenuKind_PAGE), rows, 2);
        add(E1, BODY_PAGE, FM_MenuKind_INFO);
        add(E2, BODY_PAGE, FM_MenuKind_INFO);
    }
    rowOfY = -1;
    hiddenFeature = 0;
    hiddenRoot = FM_MENU_NONE;
    linkStatusCalls = 0;
    linkNow = FM_MenuStatus_ENABLED;
    FM_MenuBody_publish();
    totalNow = FM_MenuStatus_ENABLED;
}

static unsigned int rootPageCount;

const struct FM_ModMenuRootPage *FM_ModMenu_rootPages(unsigned int *count)
{
    static const struct FM_ModMenuRootPage pages[] = {
        {FM_ID_MOD_FIRST + Y, FM_STOCK_MENU_PLACE_MY_MENU, FM_STOCK_MENU_PLACE_SETUP},
    };
    *count = rootPageCount;
    return pages;
}

UTEST(mod_menu, declared_root_page_preserves_the_stock_setup_tab)
{
    struct FM_MenuNode node;
    const FM_MenuId alias = FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU);
    rootPageCount = 1;
    boot();
    EXPECT_EQ(FM_Result_DONE, FM_Menu_getNode(ROOT, &node));
    EXPECT_EQ(2, node.child_count);
    EXPECT_EQ(MOD(Y), FM_Menu_getChildId(ROOT, 0));
    EXPECT_EQ(SETUP, FM_Menu_getChildId(ROOT, 1));
    EXPECT_EQ((FM_MenuId)ROOT, FM_Menu_getParentId(MOD(Y)));
    EXPECT_EQ((FM_MenuId)ROOT, FM_Menu_getParentId(alias));
    EXPECT_EQ(FM_Result_DONE, FM_Menu_getNode(alias, &node));
    EXPECT_EQ(MOD(Y), node.id);
    EXPECT_EQ(MOD(ONE), FM_Menu_getChildId(alias, 0));
    EXPECT_EQ(MOD(Z), FM_Menu_getChildId(SETUP, -1));
    rootPageCount = 0;
}

UTEST(mod_menu, attached_trees_merge_into_a_stock_page)
{
    struct FM_MenuNode node;
    boot();
    EXPECT_EQ((FM_MenuId)ROOT, FM_Menu_getRootId());
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SETUP, &node));
    EXPECT_EQ(10, node.child_count);
    /* A, the anchored value, W after it, SCREEN SET-UP, X after it, C, the
     * trees replacing IMAGE SIZE, then Y and Z in the page. */
    EXPECT_EQ((FM_MenuId)A, FM_Menu_getChildId(SETUP, 0));
    EXPECT_EQ(VALUE_ROW, FM_Menu_getChildId(SETUP, 1));
    EXPECT_EQ(MOD(W), FM_Menu_getChildId(SETUP, 2));
    EXPECT_EQ(SCREEN, FM_Menu_getChildId(SETUP, 3));
    EXPECT_EQ(MOD(X), FM_Menu_getChildId(SETUP, 4));
    EXPECT_EQ((FM_MenuId)C, FM_Menu_getChildId(SETUP, 5));
    EXPECT_EQ(MOD(SUBSTITUTE), FM_Menu_getChildId(SETUP, 6));
    EXPECT_EQ(MOD(SECOND_SUBSTITUTE), FM_Menu_getChildId(SETUP, 7));
    EXPECT_EQ(MOD(Y), FM_Menu_getChildId(SETUP, 8));
    EXPECT_EQ(MOD(Z), FM_Menu_getChildId(SETUP, -1));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(SETUP, 10));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(X)));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(W)));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(Z)));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(A));
    /* The anchored value keeps its own action and reads as a value. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(VALUE_ROW, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    EXPECT_EQ(FM_Id_make(500, 1), node.action);
    EXPECT_EQ(SETUP, FM_Menu_getParentId(VALUE_ROW));
}

/* A tree attached with REPLACE takes the stock row's place: the parent lists
 * the declared node there, and not the row it replaced. */
UTEST(mod_menu, a_replacing_tree_takes_the_stock_rows_place)
{
    struct FM_MenuNode node;
    int index, listed = 0, count;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SETUP, &node));
    count = node.child_count;
    EXPECT_EQ(10, count);
    EXPECT_EQ(MOD(SUBSTITUTE), FM_Menu_getChildId(SETUP, 6));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(SUBSTITUTE)));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(SUBSTITUTE), &node));
    EXPECT_EQ(FM_MenuKind_INFO, node.kind);
    EXPECT_STREQ("SUBSTITUTE", node.label.utf8);
    /* The row it replaced is not listed, and the count agrees with the list. */
    for (index = 0; index < count; ++index) {
        const FM_MenuId child = FM_Menu_getChildId(SETUP, index);
        EXPECT_TRUE(child != FM_MENU_NONE);
        EXPECT_TRUE(child != (FM_MenuId)REPLACED_ROW);
        if (child != FM_MENU_NONE) ++listed;
    }
    EXPECT_EQ(count, listed);
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(SETUP, count));
}

/* A tree whose record the stock page holds is listed where that page has
 * it, once: the page reads in one order whichever interface shows it. Here
 * the page has W first, away from the row it is attached after, and
 * SUBSTITUTE in the row it replaced. */
UTEST(mod_menu, a_tree_the_stock_page_lists_keeps_that_place)
{
    const FM_MenuId rows[] = {MOD(W), A, VALUE_ROW, SCREEN, C, MOD(SUBSTITUTE)};
    const FM_MenuId order[] = {MOD(W), A, VALUE_ROW, SCREEN, MOD(X), C, MOD(SUBSTITUTE),
                               MOD(Y), MOD(Z)};
    struct FM_MenuNode node;
    int index;
    boot();
    FM_FakeMenuProvider_setChildren(&stock, setup, rows, 6);
    FM_MenuBody_publish();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SETUP, &node));
    EXPECT_EQ(9, node.child_count);
    for (index = 0; index < 9; ++index)
        EXPECT_EQ(order[index], FM_Menu_getChildId(SETUP, index));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(SETUP, 9));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(W)));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(SUBSTITUTE)));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(W), &node));
    EXPECT_STREQ("W", node.label.utf8);
}

/* Stock's page may hold a record only after the tree was first read (at
 * boot). A new menu revision places the trees afresh, so a tree that page
 * holds since is listed once, where the page has it. */
UTEST(mod_menu, a_new_revision_lists_a_tree_the_page_holds_since_once)
{
    const FM_MenuId rows[] = {MOD(W), A, VALUE_ROW, SCREEN, C, MOD(SUBSTITUTE)};
    const FM_MenuId order[] = {MOD(W), A, VALUE_ROW, SCREEN, MOD(X), C, MOD(SUBSTITUTE),
                               MOD(Y), MOD(Z)};
    struct FM_MenuNode node;
    int index;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SETUP, &node));
    FM_FakeMenuProvider_setChildren(&stock, setup, rows, 6);
    FM_Menu_advanceRevision();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SETUP, &node));
    EXPECT_EQ(9, node.child_count);
    for (index = 0; index < 9; ++index)
        EXPECT_EQ(order[index], FM_Menu_getChildId(SETUP, index));
}

/* A body whose rows keep ids of their own names the row that stands for a
 * tree attached to the page: the tree is listed there, once. */
UTEST(mod_menu, a_tree_takes_the_place_of_the_bodys_row_for_it)
{
    const FM_MenuId order[] = {MOD(Y), VALUE_ROW, MOD(W), SCREEN, MOD(X), C, MOD(SUBSTITUTE),
                               MOD(SECOND_SUBSTITUTE), MOD(Z)};
    struct FM_MenuNode node;
    int index;
    boot();
    rowOfY = 0; /* A is the row the build wrote for Y */
    FM_MenuBody_publish();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SETUP, &node));
    EXPECT_EQ(9, node.child_count);
    for (index = 0; index < 9; ++index)
        EXPECT_EQ(order[index], FM_Menu_getChildId(SETUP, index));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(SETUP, 9));
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(Y)));
}

/* Where stock's page holds a replacing tree's record in its row's place,
 * the row has no parent. The tree is placed where that page lists it, and
 * a link to the row reaches the tree. */
UTEST(mod_menu, a_tree_whose_record_took_its_row_is_reached_there)
{
    const FM_MenuId rows[] = {A, VALUE_ROW, SCREEN, C, MOD(SUBSTITUTE)};
    struct FM_MenuNode node;
    int index;
    boot();
    for (index = 0; index < stock.node_count; ++index)
        if (stock.nodes[index].id == REPLACED_ROW) stock.nodes[index].parent = FM_MENU_NONE;
    FM_FakeMenuProvider_setChildren(&stock, setup, rows, 5);
    FM_Menu_advanceRevision();
    EXPECT_EQ(SETUP, FM_Menu_getParentId(MOD(SUBSTITUTE)));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_REPLACED_ROW), &node));
    EXPECT_EQ(MOD(SUBSTITUTE), node.target);
}

/* A link to a stock row that a tree REPLACEs is a link to that tree. */
UTEST(mod_menu, a_link_to_a_replaced_row_links_its_tree)
{
    EXPECT_EQ(MOD(LINK_TO_REPLACED_ROW), FM_ModMenu_linkTo(MOD(LINK_TO_REPLACED_ROW), MOD(SUBSTITUTE)));
    EXPECT_EQ(FM_MENU_NONE, FM_ModMenu_linkTo(MOD(LINK_TO_REPLACED_ROW), MOD(W)));
}

/* A page that lists nothing and names no view of its own is hidden, as
 * stock leaves an empty page out; a page with rows, or with a detail view
 * and no rows of its own, is not. */
UTEST(mod_menu, a_page_that_lists_nothing_is_hidden)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(EMPTY), &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(0, node.child_count);
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(Y), &node));
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(BODY), &node));
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
}

UTEST(mod_menu, a_hidden_feature_skips_the_link_status_but_keeps_its_icon)
{
    struct FM_MenuNode node;
    boot();
    hiddenFeature = 0x10001u;
    linkNow = FM_MenuStatus_DISABLED;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_X), &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(MOD(X), node.target);
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    EXPECT_EQ(0, linkStatusCalls);
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0x21u, node.icon.value);

    /* Hiding the low 16 bits alone leaves the link's own status in force. */
    hiddenFeature = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_X), &node));
    EXPECT_EQ(FM_MenuStatus_DISABLED, node.status);
    EXPECT_EQ(1, linkStatusCalls);
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0x21u, node.icon.value);
}

/* HIDE FEATURES leaves out a mod's own row, and every link to it. */
UTEST(mod_menu, a_hidden_features_tree_is_hidden_with_its_links)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(X), &node));
    EXPECT_NE(FM_MenuStatus_HIDDEN, node.status);
    hiddenRoot = MOD(X);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(X), &node));
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_X), &node));
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
}

/* A link is hidden when the body has no node at its target, so a menu
 * cannot focus or open a row that reaches nothing; a link to a row the
 * body has keeps its own status. */
UTEST(mod_menu, a_link_to_an_absent_stock_row_is_hidden)
{
    struct FM_MenuNode node;
    boot();
    EXPECT_EQ(FM_Result_REJECTED,
              FM_Menu_getNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_TOUCH_SCREEN_MODE), &node));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_ABSENT_ROW), &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_TOUCH_SCREEN_MODE), node.target);
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_VALUE_ROW), &node));
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_X), &node));
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
}

/* A link to a stock row a tree replaced reaches the tree's root, which the
 * menu lists in the row's place: the row's own id names no row any more. */
UTEST(mod_menu, a_link_to_a_replaced_stock_row_reaches_its_replacement)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(LINK_TO_REPLACED_ROW), &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(MOD(SUBSTITUTE), node.target);
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(node.target, &node));
    EXPECT_STREQ("SUBSTITUTE", node.label.utf8);
}

UTEST(mod_menu, a_mod_tree_reads_from_its_records)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(Y), &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(3, node.child_count);
    EXPECT_STREQ("Y", node.label.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(MOD(Y), 0, &node));
    EXPECT_EQ(MOD(ONE), node.id);
    EXPECT_STREQ("ONE", node.label.utf8);
    EXPECT_STREQ("1", node.value.utf8);
    EXPECT_EQ(MOD(Y), FM_Menu_getParentId(node.id));
    /* The last child links one of stock's own rows: its target is the
     * anchor's id, and the stock provider answers for that row. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(MOD(Y), -1, &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ((FM_MenuId)VALUE_ROW, node.target);
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHADOW_TONE), node.target);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(node.target, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    EXPECT_EQ(FM_Id_make(500, 1), node.action);
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(MOD(Y), 3));
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getNode(MOD(FM_modMenuNodeCount), &node));
}

UTEST(mod_menu, a_declared_label_shows_in_the_cameras_locale)
{
    struct FM_MenuNode node;
    boot();
    translating = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(Y), &node));
    EXPECT_STREQ("\351\241\265", node.label.utf8);
    /* A label the catalog does not translate shows in English. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(MOD(Y), 0, &node));
    EXPECT_STREQ("ONE", node.label.utf8);
    /* A text callback's value is runtime text; "1" has no translation. */
    EXPECT_STREQ("1", node.value.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(X), &node));
    EXPECT_STREQ("\345\200\274", node.value.utf8);
    translating = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(X), &node));
    EXPECT_STREQ("x value", node.value.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(Y), &node));
    EXPECT_STREQ("Y", node.label.utf8);
}

/* A declared page whose rows stock lists from lib/menu reads them in the
 * body's order; a page without a body page reads its declared children. */
UTEST(mod_menu, a_declared_page_lists_the_body_pages_rows)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(BODY), &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(2, node.child_count);
    EXPECT_EQ((FM_MenuId)E1, FM_Menu_getChildId(MOD(BODY), 0));
    EXPECT_EQ((FM_MenuId)E2, FM_Menu_getChildId(MOD(BODY), 1));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(MOD(BODY), 2));
    EXPECT_EQ(MOD(BODY), FM_Menu_getParentId(E1));
    EXPECT_EQ(MOD(BODY), FM_Menu_getParentId(E2));
    /* Entering and leaving the page go to the body page that holds it. */
    FM_Menu_enter(MOD(BODY));
    EXPECT_EQ((FM_MenuId)BODY_PAGE, stock.last_enter);
    FM_Menu_leave(MOD(BODY));
    EXPECT_EQ((FM_MenuId)BODY_PAGE, stock.last_leave);
    /* Y names no body page, so it lists its declared children as before. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(Y), &node));
    EXPECT_EQ(3, node.child_count);
    EXPECT_EQ(MOD(ONE), FM_Menu_getChildId(MOD(Y), 0));
}

UTEST(mod_menu, action_rows_use_the_action_icon_unless_the_row_supplies_one)
{
    static struct FM_FakeActionProvider actions;
    struct FM_MenuNode node;
    struct FM_FakeAction *action;
    boot();
    FM_FakeActionProvider_init(&actions);
    action = FM_FakeActionProvider_add(&actions, DELETE_ACTION);
    action->action.icon = (struct FM_Icon){FM_IconKind_ARTWORK, 0x123456};
    FM_FakeActionProvider_add(&actions, FM_Id_make(FM_ID_MOD_FIRST + 40, 11))->action = action->action;
    ASSERT_EQ(FM_Result_DONE, FM_Action_registerProvider(&actions.provider, FM_ID_MOD_FIRST, FM_ID_MOD_LAST));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(ACTION_ROW), &node));
    EXPECT_EQ(FM_IconKind_ARTWORK, node.icon.kind);
    EXPECT_EQ(0x123456u, node.icon.value);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(OWN_ACTION_ROW), &node));
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0x21u, node.icon.value);
    ASSERT_EQ(FM_Result_DONE, FM_ModMenu_ownNode(FILE(11), &node));
    EXPECT_EQ(FM_IconKind_ARTWORK, node.icon.kind);
    EXPECT_EQ(0x123456u, node.icon.value);
}

UTEST(mod_menu, a_node_reads_the_icon_its_function_writes)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(TOTAL), &node));
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0x21u, node.icon.value);
    /* A node that names no icon keeps the one it had: none. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(ONE), &node));
    EXPECT_EQ(FM_IconKind_NONE, node.icon.kind);
    EXPECT_EQ(0u, node.icon.value);
}

UTEST(mod_menu, a_node_without_an_icon_shows_its_body_records_artwork)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(Y), &node));
    EXPECT_EQ(FM_IconKind_ARTWORK, node.icon.kind);
    EXPECT_EQ(0x4242u, node.icon.value);
}

/* A declared page runs its own functions once per enter and leave; a page
 * that names only one runs only that one. */
UTEST(mod_menu, a_declared_page_runs_enter_and_leave_once)
{
    boot();
    FM_Menu_enter(MOD(Y));
    EXPECT_EQ(1, yEntered);
    EXPECT_EQ(0, yLeft);
    FM_Menu_leave(MOD(Y));
    EXPECT_EQ(1, yEntered);
    EXPECT_EQ(1, yLeft);
    EXPECT_EQ(0, stock.enter_count);
    EXPECT_EQ(0, stock.leave_count);
    FM_Menu_enter(MOD(FILES));
    EXPECT_EQ(1, filesEntered);
    FM_Menu_leave(MOD(FILES));
    EXPECT_EQ(0, filesLeft);
}

UTEST(mod_menu, a_node_without_enter_and_leave_runs_nothing)
{
    boot();
    FM_Menu_enter(MOD(ONE));
    FM_Menu_leave(MOD(ONE));
    FM_Menu_enter(MOD(X));
    FM_Menu_leave(MOD(X));
    EXPECT_EQ(0, yEntered);
    EXPECT_EQ(0, yLeft);
    EXPECT_EQ(0, filesEntered);
    EXPECT_EQ(0, filesLeft);
    EXPECT_EQ(0, bodyEntered);
    EXPECT_EQ(0, bodyLeft);
    EXPECT_EQ(0, stock.enter_count);
    EXPECT_EQ(0, stock.leave_count);
}

/* A page stock lists through a body page runs its functions inside the
 * body page's: entered after it, left before it. */
UTEST(mod_menu, a_body_pages_callbacks_run_around_the_body_page)
{
    boot();
    FM_Menu_enter(MOD(BODY));
    EXPECT_EQ(1, bodyEntered);
    EXPECT_EQ(1, bodyEnterSawStock);
    EXPECT_EQ(1, stock.enter_count);
    FM_Menu_leave(MOD(BODY));
    EXPECT_EQ(1, bodyLeft);
    EXPECT_EQ(0, bodyLeaveSawStock);
    EXPECT_EQ(1, stock.leave_count);
}

UTEST(mod_menu, computed_rows_take_their_place_among_declared_ones)
{
    struct FM_MenuNode node;
    boot();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(SCREEN, &node));
    EXPECT_EQ(1, node.child_count);
    EXPECT_EQ(MOD(FILES), FM_Menu_getChildId(SCREEN, 0));
    /* Two computed rows, then the declared TOTAL. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(FILES), &node));
    EXPECT_EQ(3, node.child_count);
    EXPECT_EQ(FILE(7), FM_Menu_getChildId(MOD(FILES), 0));
    EXPECT_EQ(FILE(9), FM_Menu_getChildId(MOD(FILES), 1));
    EXPECT_EQ(MOD(TOTAL), FM_Menu_getChildId(MOD(FILES), -1));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(FILE(7), &node));
    EXPECT_EQ(FILE(7), node.id);
    EXPECT_EQ(FM_MenuKind_INFO, node.kind);
    EXPECT_STREQ("a.txt", node.label.utf8);
    EXPECT_EQ(MOD(FILES), FM_Menu_getParentId(FILE(7)));
    /* A row the mod calls a page has rows of its own. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(FILE(9), &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(1, node.child_count);
    EXPECT_EQ(FILE(11), FM_Menu_getChildId(FILE(9), 0));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(FILE(9), 1));
    EXPECT_EQ(FILE(9), FM_Menu_getParentId(FILE(11)));
    /* An action a computed row names is the action for that row's item. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(FILE(11), &node));
    EXPECT_EQ(FM_MenuKind_COMMAND, node.kind);
    EXPECT_EQ(FM_Id_make(FM_ID_MOD_FIRST + 40, 11), node.action);
    /* The ROWS record itself is not a node. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getNode(MOD(FILE_ROWS), &node));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(MOD(FILE_ROWS), 0));
}

UTEST(mod_menu, a_node_reads_its_status_and_names_its_views)
{
    struct FM_MenuNode node;
    boot();
    totalNow = FM_MenuStatus_HIDDEN;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(TOTAL), &node));
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    totalNow = FM_MenuStatus_ENABLED;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(TOTAL), &node));
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(X), &node));
    EXPECT_EQ(1u, node.item_view);
    EXPECT_EQ(0u, node.detail_view);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(MOD(FILES), &node));
    EXPECT_EQ(2u, node.detail_view);
    EXPECT_TRUE(FM_MenuView_function(1) == Cell);
    EXPECT_TRUE(FM_MenuView_function(2) == Grid);
    EXPECT_TRUE(FM_MenuView_function(0) == 0);
    EXPECT_TRUE(FM_MenuView_function(3) == 0);
}

UTEST(mod_menu, enter_and_leave_reach_the_provider_that_owns_the_node)
{
    boot();
    FM_Menu_enter(ROOT);
    FM_Menu_enter(SETUP);
    EXPECT_EQ(2, stock.enter_count);
    EXPECT_EQ(SETUP, stock.last_enter);
    FM_Menu_enter(MOD(Y));                /* a mod's node: not the stock provider's */
    FM_Menu_leave(MOD(Y));
    EXPECT_EQ(2, stock.enter_count);
    EXPECT_EQ(0, stock.leave_count);
    FM_Menu_leave(SETUP);
    EXPECT_EQ(1, stock.leave_count);
    EXPECT_EQ(SETUP, stock.last_leave);
}

UTEST(mod_menu, merged_tree_conforms)
{
    boot();
    EXPECT_EQ(FM_MenuConformance_OK, FM_Menu_checkRegistered());
}

UTEST(mod_menu, finds_declared_links_without_reading_computed_rows)
{
    const FM_MenuId page = FM_Id_make(FM_ID_MOD_FIRST + Y, 0);
    EXPECT_EQ(FM_Id_make(FM_ID_MOD_FIRST + LINK_TO_X, 0),
              FM_ModMenu_linkTo(page, FM_Id_make(FM_ID_MOD_FIRST + X, 0)));
    EXPECT_EQ(FM_Id_make(FM_ID_MOD_FIRST + LINK_TO_VALUE_ROW, 0),
              FM_ModMenu_linkTo(page, FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHADOW_TONE)));
    EXPECT_EQ(FM_MENU_NONE, FM_ModMenu_linkTo(FM_Id_make(FM_ID_MOD_FIRST + FILES, 0),
                                             FILE(7)));
}

UTEST_MAIN();
