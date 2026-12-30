/* What the stock provider says a row's icon is: a stock caption's leading
 * glyph, a row's own artwork, or none. The label is the caption without the
 * glyph. */
#include "fm_stock_menu_native.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_bitmaps.h"
#include "fm_stock_resources.h"
#include "utest.h"

/* lib/resources resolves a caption named by resource; these rows carry their
 * own text. */
const char *x70_resource_caption(unsigned int resource, int omit_icon)
{
    (void)resource; (void)omit_icon;
    return 0;
}

/* lib/menu-tree: the build wrote no projection records for this table. */
const struct x70_menu_item *const FM_projectionRecords[] = {0};
const uint16_t FM_projectionRecordCount = 0;
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{ (void)item; return 0; }

enum { END = X70_MENU_CHILD_END_KEY };
static struct x70_menu_record records[8];
static struct x70_menu_node setup, glyph, art, plain, declared, byte_glyph;
static struct x70_menu_child setup_rows[] = {
    {1, &glyph}, {2, &art}, {3, &plain}, {4, &declared}, {5, &byte_glyph}, {END, 0},
};
static struct x70_menu_node setup = {.children_18 = setup_rows, .records_1c = records};
static struct x70_menu_node glyph = {.parent_14 = &setup};
static struct x70_menu_node art = {.parent_14 = &setup};
static struct x70_menu_node plain = {.parent_14 = &setup};
static struct x70_menu_node declared = {.parent_14 = &setup};
static struct x70_menu_node byte_glyph = {.parent_14 = &setup};

/* lib/menu/rows: the table above, one row at a time. */
/* No row here is a record the build wrote for a tree node. */
const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int raw)
{
    (void)node;
    (void)raw;
    return 0;
}

int x70_menu_node_raw_row(const struct x70_menu_node *node, unsigned int raw,
                          struct x70_menu_row *row)
{
    if (node != &setup || raw >= 5) return -1;
    *row = (struct x70_menu_row){.parent = node, .child = setup_rows[raw].node,
        .node = setup_rows[raw].node, .key = (unsigned int)setup_rows[raw].key,
        .raw = (unsigned short)raw, .status = 0};
    switch (raw) {
    case 0: row->kind = X70_MENU_ROW_CHOICE; row->label = 101; break;
    case 1: row->kind = X70_MENU_ROW_CHOICE; row->label = 102; row->icon = 0xff00042au; break;
    case 2: row->kind = X70_MENU_ROW_VALUE; row->label = 103; break;
    case 3: row->kind = X70_MENU_ROW_VALUE; row->label_text = "MOD ROW";
        row->icon = 0x1234u; break;
    case 4: row->kind = X70_MENU_ROW_VALUE; row->label = 105; break;
    }
    return 1;
}

/* lib/menu: this table has no declarations. */
unsigned int x70_menu_item_value_resource(const struct x70_menu_item *item)
{ (void)item; return 0; }
int x70_menu_page_present(const struct x70_menu_item *opener) { (void)opener; return 0; }
int x70_menu_page_present_end(const struct x70_menu_item *opener) { (void)opener; return 0; }
unsigned int x70_menu_artwork_icon(const struct x70_menu_item *item, int option, unsigned int role)
{
    (void)item; (void)option; (void)role;
    return 0;
}

int x70_menu_root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                       unsigned int capacity)
{
    (void)capacity;
    if (root != &setup) return 0;
    tabs[0] = (struct x70_menu_tab){.root = root, .title = 200u};
    return 1;
}

unsigned int action_current(const struct fujimod_action *action) { (void)action; return 0; }
/* lib/menu/rows: no row here lists a choice table. */
int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{ (void)node; (void)key; return -1; }
unsigned int x70_menu_node_option_artwork(const struct x70_menu_node *node, unsigned int key)
{ (void)node; (void)key; return 0; }
void x70_menu_node_option_caption(const struct x70_menu_node *node, unsigned int key,
                                  int omit_icon, char *out, unsigned int capacity)
{ (void)node; (void)key; (void)omit_icon; (void)capacity; out[0] = 0; }
void action_caption(const struct fujimod_action *action, unsigned int key, char *out,
                    unsigned int capacity)
{ (void)action; (void)key; (void)capacity; out[0] = 0; }
unsigned int x70_menu_row_value_resource(const struct x70_menu_row *row, unsigned int key)
{ (void)row; (void)key; return 0; }

/* lib/resources: stock's caption, and the same without its leading icon. */
int FM_StockResources_text(FM_StockResource handle, char *utf8, unsigned int capacity,
                           unsigned int *bytes)
{
    const char *text = handle == 101u ? "\xef\x80\xaf" "QUALITY" :
        handle == 102u ? "ARTWORK ROW" : handle == 103u ? "PLAIN ROW" :
        handle == 105u ? "\xee\x84\x80" "TEXT" : handle == 200u ? "SET-UP" : "ROW";
    unsigned int length = (unsigned int)strlen(text) + 1;
    *bytes = length;
    if (capacity < length) return -1;
    memcpy(utf8, text, length);
    return 1;
}

/* lib/resources: this table names no text resource, so no row has a
 * resource icon of its own. */
const struct x70_text_resource *x70_text_view(x70_resource_id resource, struct x70_text_view *view)
{ (void)resource; (void)view; return 0; }
int x70_text_id(x70_resource_id resource)
{ (void)resource; return 0; }
const struct x70_bitmap_text_icon *x70_bitmap_text_icon(unsigned int resource)
{ (void)resource; return 0; }
const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int resource)
{ (void)resource; return 0; }

const struct x70_menu_node *FM_StockMenu_anchor(FM_StockMenuPlace anchor)
{ return anchor == FM_STOCK_MENU_PLACE_SETUP ? &setup : 0; }

UTEST(stock_icons, provider_keeps_the_stock_icon_beside_the_label)
{
    struct FM_MenuNode node;
    FM_MenuId page;

    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);

    /* Stock's caption begins with U+F02F: that glyph is the row's icon and
     * the row's label is the rest. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 0, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0xf02fu, node.icon.value);
    EXPECT_STREQ("QUALITY", node.label.utf8);
    EXPECT_EQ(101u, node.label.resource);

    /* A row's own artwork is its icon, and does not change its label. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 1, &node));
    EXPECT_EQ(FM_IconKind_ARTWORK, node.icon.kind);
    EXPECT_EQ(0xff00042au, node.icon.value);
    EXPECT_STREQ("ARTWORK ROW", node.label.utf8);

    /* A caption with no leading icon leaves the row without one. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 2, &node));
    EXPECT_EQ(FM_IconKind_NONE, node.icon.kind);
    EXPECT_STREQ("PLAIN ROW", node.label.utf8);

    /* A declared label and artwork: the provider resolves the text and
     * keeps the artwork. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 3, &node));
    EXPECT_EQ(FM_IconKind_ARTWORK, node.icon.kind);
    EXPECT_EQ(0x1234u, node.icon.value);
    EXPECT_STREQ("MOD ROW", node.label.utf8);

    /* U+E100 is a byte-encoded font character, not an icon: stock's caption
     * does not omit it and the provider must not strip it from the label. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(FM_IconKind_NONE, node.icon.kind);
    EXPECT_STREQ("\xee\x84\x80" "TEXT", node.label.utf8);
}

UTEST_MAIN()
