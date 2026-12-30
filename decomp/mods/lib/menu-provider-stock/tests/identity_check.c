/* The EXR II identity provider over the stock provider's page anchors: every
 * occurrence name this body binds resolves to exactly one row and back, a
 * name it does not bind (or whose row its current table lacks) stays
 * unresolved, and neither a top-level menu nor MY MENU's own tab is a
 * pinnable stock row. */
#include "fm_menu_declarations.h"
#include "fm_my_menu.h"
#include "fm_mod_menu.h"
#include "fm_stock_identity.h"
#include "fm_stock_names.h"
#include "fm_stock_menu_native.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "fm_stock_resources.h"
#include "utest.h"
#include <string.h>

enum { END = X70_MENU_CHILD_END_KEY, ROWS_CAPACITY = 64 };

static const char *const references[] = {
#define REFERENCE(reference, page_anchor, stock_key) reference,
    FM_STOCK_IDENTITY_ROWS(REFERENCE)
#undef REFERENCE
};
#define REFERENCES ((unsigned int)(sizeof references / sizeof references[0]))

static struct x70_menu_node shooting, raw_conversion, setup;
static struct x70_menu_node row_nodes[ROWS_CAPACITY];
static struct x70_menu_child shooting_rows[ROWS_CAPACITY], raw_rows[ROWS_CAPACITY], setup_rows[ROWS_CAPACITY];
static struct x70_menu_record records[1];
static unsigned int shooting_count, raw_count, setup_count;

/* The pages whose rows the target names. */
static struct x70_menu_node *page_of(FM_StockMenuPlace anchor)
{
    return anchor == FM_STOCK_MENU_PLACE_SHOOTING ? &shooting :
        anchor == FM_STOCK_MENU_PLACE_RAW_CONVERSION ? &raw_conversion :
        anchor == FM_STOCK_MENU_PLACE_SETUP ? &setup : 0;
}

/* The body's stock tables, holding exactly the rows the generated table
 * names except the one at index `omit` (-1 keeps them all). */
static int build(int omit)
{
    unsigned int index = 0;
    shooting = (struct x70_menu_node){.children_18 = shooting_rows, .records_1c = records, .value_c = 1};
    raw_conversion = (struct x70_menu_node){.children_18 = raw_rows, .records_1c = records, .value_c = 1};
    setup = (struct x70_menu_node){.children_18 = setup_rows, .records_1c = records, .value_c = 1};
    shooting_count = raw_count = setup_count = 0;
#define ADD(reference, page_anchor, stock_key) do { \
        struct x70_menu_node *page = page_of(page_anchor); \
        struct x70_menu_child *children; \
        unsigned int *count; \
        if (!page || index == ROWS_CAPACITY) return 1; \
        children = page->children_18; \
        count = page == &shooting ? &shooting_count : page == &setup ? &setup_count : &raw_count; \
        row_nodes[index] = (struct x70_menu_node){.parent_14 = page}; \
        if ((int)index != omit) { \
            children[*count] = (struct x70_menu_child){.key = (int)(stock_key), .node = &row_nodes[index]}; \
            ++*count; \
        } \
        ++index; \
    } while (0);
    FM_STOCK_IDENTITY_ROWS(ADD)
#undef ADD
    shooting_rows[shooting_count] = (struct x70_menu_child){.key = END, .node = 0};
    raw_rows[raw_count] = (struct x70_menu_child){.key = END, .node = 0};
    setup_rows[setup_count] = (struct x70_menu_child){.key = END, .node = 0};
    return 0;
}

/* The body's anchor mapping: the pages this table names the rows of. */
const struct x70_menu_node *FM_StockMenu_anchor(FM_StockMenuPlace anchor)
{
    return page_of(anchor);
}

/* lib/menu/rows and lib/menu, for these tables. */
/* No menu is open here: the projection has no popup, page or refresh. */
const struct x70_menu_item *x70_menu_internal_active_item(void) { return 0; }
const struct x70_menu_item *x70_menu_page_opener(void) { return 0; }
void x70_menu_refresh(void) {}

int x70_menu_node_raw_row(const struct x70_menu_node *node, unsigned int raw,
                          struct x70_menu_row *row)
{
    if (!node || !node->children_18 || raw >= 1000) return -1;
    if (node->children_18[raw].key == END) return -1;
    *row = (struct x70_menu_row){.parent = node, .child = node->children_18[raw].node,
        .node = node->children_18[raw].node, .key = (unsigned int)node->children_18[raw].key,
        .raw = (unsigned short)raw, .label_text = "ROW", .kind = X70_MENU_ROW_CHOICE};
    return 1;
}

const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int raw)
{
    (void)node; (void)raw;
    return 0;
}

unsigned int x70_menu_item_value_resource(const struct x70_menu_item *item)
{ (void)item; return 0; }
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{ (void)item; return 0; }
int x70_menu_page_present(const struct x70_menu_item *opener) { (void)opener; return 0; }
int x70_menu_page_present_end(const struct x70_menu_item *opener) { (void)opener; return 0; }
int x70_menu_close(void) { return -1; }
/* This fixture has no hidden features. */
int x70_menu_item_shown_by_feature(const struct x70_menu_item *item)
{ (void)item; return 1; }
unsigned int x70_menu_artwork_icon(const struct x70_menu_item *item, int option, unsigned int role)
{ (void)item; (void)option; (void)role; return 0; }
int x70_menu_root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                       unsigned int capacity)
{ (void)root; (void)tabs; (void)capacity; return 0; }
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
{ (void)row; return 0x700u + key; }
int FM_StockResources_text(FM_StockResource handle, char *utf8, unsigned int capacity,
                           unsigned int *bytes)
{ (void)handle; (void)utf8; (void)capacity; (void)bytes; return 0; }
const struct x70_text_resource *x70_text_view(x70_resource_id resource, struct x70_text_view *view)
{ (void)resource; (void)view; return 0; }
int x70_text_id(x70_resource_id resource)
{ (void)resource; return 0; }
const char *x70_resource_caption(unsigned int resource, int omit_icon)
{ (void)resource; (void)omit_icon; return 0; }
const struct x70_bitmap_text_icon *x70_bitmap_text_icon(unsigned int resource)
{ (void)resource; return 0; }
const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int resource)
{ (void)resource; return 0; }
/* The build's table of records; this check writes none. */
const struct x70_menu_item *const FM_projectionRecords[] = {0};
const uint16_t FM_projectionRecordCount = 0;

/* The declarations' own callbacks, which this check never runs. */
void Identity_pinText(struct FM_Text *out) { (void)out; }
int Identity_rowCount(uint32_t parent) { (void)parent; return 0; }
void Identity_rowNode(uint32_t item, struct FM_MenuNode *out) { (void)item; (void)out; }
void Identity_focalText(struct FM_Text *out) { (void)out; }

UTEST(identity, every_bound_occurrence_resolves_to_its_own_row_and_back)
{
    static FM_MenuId seen[ROWS_CAPACITY];
    unsigned int count = 0;
    FM_StockMenu_boot();
    ASSERT_EQ(0, build(-1));
    const struct FM_MyMenuIdentity *identity = FM_MyMenu_stockIdentity();
    ASSERT_TRUE(identity);
    ASSERT_EQ(FM_STOCK_IDENTITY_COUNT, REFERENCES);
#define CHECK(reference, page_anchor, stock_key) do { \
        struct FM_MenuNode node; \
        FM_MenuId id = FM_MyMenu_resolve(identity, reference); \
        ASSERT_NE(FM_MENU_NONE, id); \
        EXPECT_TRUE(FM_Menu_stockPinnable(id)); \
        ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(id, &node)); \
        ASSERT_STREQ(reference, FM_MyMenu_name(identity, id)); \
        ASSERT_EQ(id, FM_MyMenu_resolve(identity, reference)); \
        ASSERT_EQ(FM_Id_number(FM_StockMenu_id(page_of(page_anchor))), FM_Id_number(id)); \
        for (unsigned int other = 0; other < count; ++other) ASSERT_NE(seen[other], id); \
        seen[count++] = id; \
    } while (0);
    FM_STOCK_IDENTITY_ROWS(CHECK)
#undef CHECK
    ASSERT_EQ(FM_STOCK_IDENTITY_COUNT, count);
}

UTEST(identity, a_name_the_body_does_not_bind_stays_unresolved)
{
    FM_StockMenu_boot();
    ASSERT_EQ(0, build(-1));
    const struct FM_MyMenuIdentity *identity = FM_MyMenu_stockIdentity();
#define UNBOUND(reference) ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, reference));
    FM_STOCK_IDENTITY_UNBOUND(UNBOUND)
#undef UNBOUND
    ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, "stock:shooting.nonexistent"));
    ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, "shooting.iso"));
    ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, ""));
    ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, 0));
    ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, "mod:any_page"));
}

UTEST(identity, a_bound_name_whose_row_is_absent_stays_unresolved)
{
    FM_StockMenu_boot();
    ASSERT_EQ(0, build(0));
    const struct FM_MyMenuIdentity *identity = FM_MyMenu_stockIdentity();
    ASSERT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, references[0]));
    for (unsigned int index = 1; index < REFERENCES; ++index)
        EXPECT_NE(FM_MENU_NONE, FM_MyMenu_resolve(identity, references[index]));
}

UTEST(identity, pages_and_my_menus_own_tab_are_not_stock_rows)
{
    FM_StockMenu_boot();
    ASSERT_EQ(0, build(-1));
    const struct FM_MyMenuIdentity *identity = FM_MyMenu_stockIdentity();
    EXPECT_TRUE(!FM_Menu_stockReference(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING)));
    EXPECT_TRUE(!FM_Menu_stockReference(FM_Menu_placeId(FM_STOCK_MENU_PLACE_RAW_CONVERSION)));
    EXPECT_TRUE(!FM_Menu_stockReference(FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU)));
    EXPECT_TRUE(!FM_MyMenu_name(identity, FM_Menu_placeId(FM_STOCK_MENU_PLACE_MY_MENU)));
    EXPECT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, "stock:my_menu"));
    EXPECT_TRUE(!FM_Menu_stockReference(FM_MENU_NONE));
    EXPECT_FALSE(FM_Menu_stockPinnable(FM_MENU_NONE));
    EXPECT_TRUE(!FM_Menu_stockReference(FM_Id_make(FM_ID_MOD_FIRST, 1)));
}

/* The build names no node of an interface tree, so MY MENU never pins its
 * own page, group or rows; a named mod page still resolves by its path. */
UTEST(identity, an_interface_tree_names_none_of_its_own_nodes)
{
    FM_StockMenu_boot();
    ASSERT_EQ(0, build(-1));
    const struct FM_MyMenuIdentity *identity = FM_MyMenu_stockIdentity();
    EXPECT_TRUE(!FM_ModMenu_reference(FM_MENU_my_menu));
    EXPECT_TRUE(!FM_ModMenu_reference(FM_MENU_my_menu__customize));
    EXPECT_TRUE(!FM_ModMenu_reference(FM_MENU_my_menu__customize__identity_open));
    EXPECT_TRUE(!FM_MyMenu_name(identity, FM_MENU_my_menu));
    EXPECT_TRUE(!FM_MyMenu_name(identity, FM_MENU_my_menu__customize));
    EXPECT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, "mod:my_menu"));
    EXPECT_EQ(FM_MENU_NONE, FM_MyMenu_resolve(identity, "mod:my_menu.customize"));
#ifdef FM_MENU_mount
    ASSERT_STREQ("mod:mount", FM_ModMenu_reference(FM_MENU_mount));
    ASSERT_STREQ("mod:mount", FM_MyMenu_name(identity, FM_MENU_mount));
    EXPECT_EQ(FM_MENU_mount, FM_MyMenu_resolve(identity, "mod:mount"));
#endif
}

UTEST_MAIN()
