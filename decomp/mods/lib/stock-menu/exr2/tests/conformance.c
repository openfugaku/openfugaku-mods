#include <assert.h>
#include <string.h>

#include "fm_stock_menu_exr2.h"
#include "fm_stock_menu.h"

/* The check's own availability answers, indexed by the low key bits. */
const unsigned char fixture_availability[16] = {
    0, 0, 0, 0, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
unsigned int fixture_mode = FM_STOCK_MENU_MODE_REC;

int ui_translate_setting_value(int mode, unsigned int root, int setting)
{ (void)mode; (void)root; return setting == 0x1d9 ? 1 : 0; }

static struct FM_StockMenuExr2Record records4[] = {
    {{0x100, 0x101, 0x102, 0x103, 0x104, 0x105, 0x106, 0x107}},
    {{0x200, 0x201, 0x202, 0x203, 0x204, 0x205, 0x206, 0x207}},
    {{0x300, 0x301, 0x302, 0x303, 0x304, 0x305, 0x306, 0x307}},
    {{0x400, 0x401, 0x402, 0x403, 0x404, 0x405, 0x406, 0x407}}
};
static struct FM_StockMenuExr2Record records1[] = {{{0x120, 0x121, 0, 0, 0, 0, 0, 0}}};
static struct FM_StockMenuExr2Record records2[] = {
    {{0x9, 0xa, 0, 0, 0, 0, 0, 0}}, {{0xb, 0xc, 0, 0, 0, 0, 0, 0}}
};

/* A value's option table: type 3, so never a page. */
static struct FM_StockMenuExr2Child value_children[] = {
    {1, 0}, {2, 0}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
};
static struct FM_StockMenuExr2Node value_node, hidden_node;

/* A page: type 0 with child settings and no options. */
static struct FM_StockMenuExr2Child page_children[] = {
    {7, 0}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
};
static struct FM_StockMenuExr2Node page_node, page_leaf;

static struct FM_StockMenuExr2Child shooting_children[] = {
    {1, 0}, {2, 0}, {3, 0}, {4, 0}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
};
static struct FM_StockMenuExr2Node shooting, setup, playback, quick;

/* Q's tiles hold setting nodes under their own keys. */
static struct FM_StockMenuExr2Child quick_children[] = {
    {0x130, 0}, {0x140, 0}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
};
static struct FM_StockMenuExr2Node quick_first, quick_second;

/* FUNCTION (Fn) SETTING's page lists one row per button. */
static struct FM_StockMenuExr2Child fn_children[] = {
    {0, 0}, {1, 0}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
};
static struct FM_StockMenuExr2Node fn_first, fn_second;

struct FM_StockMenuExr2Node *fixture_roots[4] = {
    &shooting, &setup, &playback, &quick
};
struct FM_StockMenuExr2Node fixture_fn __asm__("ui_qfn_fn_buttons_node");

/* The stock nodes anchors.c names; this check leaves them empty, so every
 * named page resolves to none. */
struct FM_StockMenuExr2Node ui_shooting_menu_node, ui_setup_menu_node;
struct FM_StockMenuExr2Node ui_screen_setup_node, ui_save_data_menu_node;
struct FM_StockMenuExr2Node ui_power_management_node, ui_af_mf_setting_node;
struct FM_StockMenuExr2Node ui_movie_menu_node, ui_raw_conversion_node;
struct FM_StockMenuExr2Node ui_button_dial_menu_node, ui_edit_custom_setting_node;
struct FM_StockMenuExr2Node ui_select_custom_setting_node;

static void nodeInit(struct FM_StockMenuExr2Node *node, int type, int setting,
                     struct FM_StockMenuExr2Child *children,
                     struct FM_StockMenuExr2Record *records)
{
    memset(node, 0, sizeof *node);
    *(int *)((unsigned char *)node + FM_STOCK_MENU_EXR2_TYPE_OFFSET) = type;
    *(int *)((unsigned char *)node + FM_STOCK_MENU_EXR2_SETTING_OFFSET) = setting;
    node->children = children;
    node->records = records;
}

static void setParent(struct FM_StockMenuExr2Node *node, struct FM_StockMenuExr2Node *parent)
{
    uint32_t address = (uint32_t)(uintptr_t)parent;
    memcpy((unsigned char *)node + FM_STOCK_MENU_EXR2_PARENT_OFFSET, &address, sizeof address);
}

static int checkChoice(void *context, unsigned int key, unsigned int allowed)
{
    unsigned int *seen = context;
    assert(key == (*seen == 0 ? 1u : *seen == 1 ? 5u : 4u));
    assert(allowed == (*seen == 0));
    ++*seen;
    return 1;
}

int main(void)
{
    struct FM_StockMenuCapabilities caps;
    struct FM_StockMenuItem first, pageRow, command, hidden, byId;
    FM_StockMenuPage shootingPage, setupPage, playbackPage;
    FM_StockMenuPage rowPageNumber;
    FM_StockMenuRow placeRow;
    FM_StockSetting setting;
    FM_StockResource resource;
    unsigned int count, rowIndex, key, allowed;

    nodeInit(&value_node, 3, 0x1d9, value_children, records2);
    nodeInit(&hidden_node, 3, 0x280, value_children, records2);
    nodeInit(&page_leaf, 3, 0x1ca, value_children, records2);
    nodeInit(&page_node, 0, 0x120, page_children, records1);
    page_children[0].node = &page_leaf;
    nodeInit(&shooting, 0, 0x100, shooting_children, records4);
    shooting_children[0].node = &value_node;
    shooting_children[1].node = &page_node;
    shooting_children[3].node = &hidden_node;
    nodeInit(&setup, 0, 0x101, page_children, records1);
    nodeInit(&playback, 0, 0x102, page_children, records1);
    nodeInit(&quick, 0, 0x103, quick_children, records2);
    nodeInit(&quick_first, 3, 0x1d9, value_children, records2);
    nodeInit(&quick_second, 3, 0x280, value_children, records2);
    quick_children[0].node = &quick_first;
    quick_children[1].node = &quick_second;
    nodeInit(&fn_first, 3, 0x171, value_children, records2);
    nodeInit(&fn_second, 3, 0x172, value_children, records2);
    fn_children[0].node = &fn_first;
    fn_children[1].node = &fn_second;
    nodeInit(&fixture_fn, 0, 0x171, fn_children, records2);
    setParent(&page_node, &shooting);
    setParent(&value_node, &shooting);
    setParent(&hidden_node, &shooting);
    setParent(&page_leaf, &page_node);

    assert(FM_StockMenu_capabilities(&caps) == 1 && caps.q_layout && caps.fn_layout);
    assert(FM_StockMenu_capabilities(0) == -1);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &shootingPage) == 1 && shootingPage == 1);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SETUP, &setupPage) == 1 && setupPage == 2);
    assert(FM_StockMenu_root(FM_STOCK_MENU_PLAYBACK, &playbackPage) == 1 && playbackPage == 3);
    assert(FM_StockMenu_root((enum FM_StockMenuRoot)9, &setupPage) == 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SETUP, 0) == -1);

    assert(FM_StockMenu_rowCount(shootingPage, &count) == 1 && count == 4);
    assert(FM_StockMenu_rowCount(99, &count) == 0);
    assert(FM_StockMenu_rowCount(shootingPage, 0) == -1);
    assert(FM_StockMenu_row(shootingPage, 0, &first) == 1);
    assert(first.kind == FM_STOCK_MENU_SETTING && first.setting == 0x1d9 && first.child == 0);
    assert(first.caption == 0x100 && first.listed == 1 && first.status == 0);
    assert(first.key == 1);
    assert(FM_StockMenu_row(shootingPage, 1, &pageRow) == 1);
    assert(pageRow.kind == FM_STOCK_MENU_PAGE && pageRow.child > 3 && pageRow.setting == 0);
    assert(pageRow.key == 2);
    assert(FM_StockMenu_rowPage(first.id, &rowPageNumber, &rowIndex) == 1 &&
           rowPageNumber == shootingPage && rowIndex == 0);
    assert(FM_StockMenu_rowPage(pageRow.id, &rowPageNumber, &rowIndex) == 1 &&
           rowPageNumber == shootingPage && rowIndex == 1);
    assert(FM_StockMenu_rowByKey(shootingPage, 2, &placeRow) == 1 && placeRow == pageRow.id);
    assert(FM_StockMenu_rowByKey(shootingPage, 0x7fff, &placeRow) == 0);
    assert(FM_StockMenu_pageSetting(shootingPage, &setting) == 1 && setting == 0x100);
    assert(FM_StockMenu_pageSetting(pageRow.child, &setting) == 1 && setting == 0x120);
    assert(FM_StockMenu_pageSetting(99, &setting) == 0 &&
           FM_StockMenu_pageSetting(shootingPage, 0) == -1);
    assert(FM_StockMenu_rowCount(pageRow.child, &count) == 1 && count == 1);
    assert(FM_StockMenu_row(shootingPage, 2, &command) == 1);
    assert(command.kind == FM_STOCK_MENU_COMMAND && command.child == 0 && command.setting == 0);
    assert(FM_StockMenu_row(shootingPage, 3, &hidden) == 1 && hidden.listed == 0 &&
           hidden.status == 3);
    assert(FM_StockMenu_row(shootingPage, 4, &hidden) == 0);
    assert(FM_StockMenu_row(99, 0, &hidden) == 0);
    assert(FM_StockMenu_row(shootingPage, 0, 0) == -1);

    assert(FM_StockMenu_find(first.id, &byId) == 1 && byId.id == first.id &&
        byId.caption == first.caption && byId.setting == first.setting);
    assert(FM_StockMenu_find(hidden.id, &byId) == 1 && byId.listed == 0);
    assert(FM_StockMenu_find(0, &byId) == 0 && FM_StockMenu_find(999, &byId) == 0);
    assert(FM_StockMenu_find(first.id, 0) == -1);

    /* The mode lists one of the two top pages; SET-UP stays. */
    assert(FM_StockMenu_row(playbackPage, 0, &byId) == 1 && byId.listed == 0);
    fixture_mode = FM_STOCK_MENU_MODE_PLAY;
    assert(FM_StockMenu_row(playbackPage, 0, &byId) == 1 && byId.listed == 1);
    assert(FM_StockMenu_row(shootingPage, 0, &byId) == 1 && byId.listed == 0);
    assert(FM_StockMenu_row(setupPage, 0, &byId) == 1 && byId.listed == 1);
    fixture_mode = FM_STOCK_MENU_MODE_REC;

    assert(FM_StockMenu_qCount() == 2);
    assert(FM_StockMenu_qSetting(0, &setting) == 1 && setting == 0x1d9);
    assert(FM_StockMenu_qSetting(1, &setting) == 1 && setting == 0x280);
    assert(FM_StockMenu_qSetting(2, &setting) == 0);
    assert(FM_StockMenu_qSetting(0, 0) == -1);
    assert(FM_StockMenu_qKey(0, &key) == 1 && key == 1);
    assert(FM_StockMenu_qKey(1, &key) == 1 && key == 0);
    assert(FM_StockMenu_qKey(2, &key) == 0 && FM_StockMenu_qKey(0, 0) == -1);
    assert(FM_StockMenu_qChoiceCount(0, &count) == 1 && count == 2);
    assert(FM_StockMenu_qChoiceKey(0, 0, &key) == 1 && key == 1);
    assert(FM_StockMenu_qChoiceKey(0, 1, &key) == 1 && key == 2);
    assert(FM_StockMenu_qChoiceKey(0, 2, &key) == 0 &&
           FM_StockMenu_qChoiceKey(0, 0, 0) == -1);
    assert(FM_StockMenu_qChoiceAllowed(0, 1, &allowed) == 1 && allowed == 1);
    assert(FM_StockMenu_qChoiceAllowed(0, 4, &allowed) == 0);
    /* Disabled options stay listed. Only type 5 also lists hidden ones. */
    struct FM_StockMenuExr2Child choices[] = {
        {1, 0}, {5, 0}, {4, 0}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
    };
    unsigned int seen = 0;
    nodeInit(&quick_second, 3, 0x280, choices, records4);
    assert(FM_StockMenu_qVisitChoices(1, checkChoice, &seen) == 1 && seen == 2);
    seen = 0;
    nodeInit(&quick_second, 5, 0x280, choices, records4);
    assert(FM_StockMenu_qVisitChoices(1, checkChoice, &seen) == 1 && seen == 3);
    nodeInit(&quick_second, 3, 0x280, value_children, records2);
    assert(FM_StockMenu_qVisitChoices(2, checkChoice, &seen) == 0);
    assert(FM_StockMenu_qVisitChoices(0, 0, &seen) == -1);
    assert(FM_StockMenu_qRecord(0x1d9, 1, 0, &resource) == 1 && resource == 0x9);
    assert(FM_StockMenu_qRecord(0x1d9, 2, 1, &resource) == 1 && resource == 0xc);
    assert(FM_StockMenu_qRecord(0x999, 1, 0, &resource) == 0);
    assert(FM_StockMenu_qRecord(0x1d9, 1, FM_STOCK_MENU_EXR2_RECORD_WORDS, &resource) == -1);
    assert(FM_StockMenu_qTileRecord(0, 0, &resource) == 1 && resource == 0x9);
    assert(FM_StockMenu_qTileRecord(1, 1, &resource) == 1 && resource == 0xc);
    assert(FM_StockMenu_qTileRecord(2, 0, &resource) == 0);
    assert(FM_StockMenu_fnCount() == 2);
    assert(FM_StockMenu_fnSetting(0, &setting) == 1 && setting == 0x171);
    assert(FM_StockMenu_fnSetting(1, &setting) == 1 && setting == 0x172);
    assert(FM_StockMenu_fnSetting(2, &setting) == 0);
    assert(FM_StockMenu_fnSetting(0, 0) == -1);

    /* A top page has no opening row, and an unknown place is absent. */
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_SHOOTING, &placeRow) == 0);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_NONE, &placeRow) == 0);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_COUNT, &placeRow) == 0);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_ISO, &placeRow) == 0);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_ISO, 0) == -1);

    /* A row place follows its row: a mod's row that takes the stock row's
     * place, stock's row when it comes back, and a row that moves. */
    struct FM_StockMenuExr2Child places[] = {
        {9, &page_node}, {0, &value_node}, {FM_STOCK_MENU_EXR2_END_KEY, 0}
    };
    nodeInit(&ui_shooting_menu_node, 0, 0x100, places, records4);
    assert(FM_StockMenu_anchor(FM_STOCK_MENU_PLACE_ISO) == &value_node);
    places[1].node = &hidden_node;
    assert(FM_StockMenu_anchor(FM_STOCK_MENU_PLACE_ISO) == &hidden_node);
    places[1].node = &value_node;
    assert(FM_StockMenu_anchor(FM_STOCK_MENU_PLACE_ISO) == &value_node);
    places[0] = places[1];
    places[1] = (struct FM_StockMenuExr2Child){9, &page_node};
    assert(FM_StockMenu_anchor(FM_STOCK_MENU_PLACE_ISO) == &value_node);
    places[0].key = 8;
    assert(FM_StockMenu_anchor(FM_STOCK_MENU_PLACE_ISO) == 0);

    /* A table the build never wrote is not a catalog. */
    shooting.children = 0;
    assert(FM_StockMenu_rowCount(shootingPage, &count) == -1);
    assert(FM_StockMenu_row(shootingPage, 0, &byId) == -1);
    return 0;
}
