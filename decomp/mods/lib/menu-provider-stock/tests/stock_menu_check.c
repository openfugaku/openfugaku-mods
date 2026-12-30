/* The menu provider over a small table: pages and their rows get stable
 * ids, a second row to a page is a link, hidden rows keep their place, and
 * the tree passes the conformance walk. */
#include "fujimod_actions.h"
#include "conformance.h"
#include "fm_stock_menu_native.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_bitmaps.h"
#include "x70_resources.h"
#include "fm_stock_resources.h"
#include "utest.h"

/* lib/resources resolves a caption named by resource; these rows carry their
 * own text. */
const char *x70_resource_caption(unsigned int resource, int omit_icon)
{
    (void)omit_icon;
    return resource == 0x2000u ? "AE-L" :
        resource == 0x1001u ? "\xef\x88\x87" : 0;
}

/* SET-UP holds SOUND (a page), a value, a hidden value and a second row to
 * SOUND. SOUND holds a heading and a command. SHOOTING holds one value. */
enum { END = X70_MENU_CHILD_END_KEY };
static struct x70_menu_record records[6];
static struct x70_menu_node setup, sound, shooting, value_row, mod_icon_row, mod_glyph_row,
    item_page, broken_page;
static int sound_hidden;
static struct x70_menu_child setup_rows[] = {{1, &sound}, {2, &value_row}, {3, 0}, {4, &sound},
    {5, &mod_icon_row}, {6, &mod_glyph_row}, {7, &item_page}, {8, &broken_page}, {END, 0}};
/* A mod page several rows open: no table lists it as a child. */
static struct x70_menu_child shared_rows[] = {{1, 0}, {END, 0}};
static struct x70_menu_node shared = {.children_18 = shared_rows, .records_1c = records};
static struct x70_menu_child sound_rows[] = {{1, 0}, {2, 0}, {END, 0}};
static struct x70_menu_child shooting_rows[] = {{1, 0}, {END, 0}};
static struct x70_menu_node setup = {.children_18 = setup_rows, .records_1c = records};
static struct x70_menu_node sound = {.parent_14 = &setup, .children_18 = sound_rows,
                                     .records_1c = records};
static struct x70_menu_node shooting = {.children_18 = shooting_rows, .records_1c = records};
static struct x70_menu_node value_row = {.parent_14 = &setup};
/* Two stock rows a mod relabeled with lib/resources text resources. */
static struct x70_menu_node mod_icon_row = {.parent_14 = &setup};
static struct x70_menu_node mod_glyph_row = {.parent_14 = &setup};
/* A page whose rows are a mod's items, and one whose table was never built:
 * its slot kept the word 1 where the child table's address belongs. */
static struct x70_menu_child item_page_rows[] = {{1, 0}, {2, 0}, {3, 0}, {END, 0}};
static struct x70_menu_node item_page = {.parent_14 = &setup, .children_18 = item_page_rows,
                                        .records_1c = records};
static struct x70_menu_node broken_page = {.parent_14 = &setup, .children_18 = (void *)1,
                                          .records_1c = records};
static const struct x70_menu_item item_page_item = {.label = "HIDE FILMS"};
/* A hand-written row that draws its own value: the short form stock's row
 * shows, named by the resource it carries. */
static const struct x70_menu_item item_value_item = {
    .label = "AE/AF-LOCK MODE", .value_resource = 0x2000u};

/* SET-UP's sixth row as a check box that also opens the shared page. */
static int boxed;
static const struct x70_menu_item boxed_item = {.label = "2:1"};

/* One row can have a setting's action (`with_choice`): what stock's choice
 * says it holds, and what the row's action says. */
static struct fujimod_action stock_choice;
static int with_choice;
static unsigned int choice_holds;
static uint32_t action_holds = FM_ACTION_NONE;
/* That row's options can be a table whose records name neither text nor
 * artwork, as MIC LEVEL ADJUSTMENT's level meters do. */
static int pictured;
static struct x70_menu_child pictured_rows[] = {{0, 0}, {1, 0}, {END, 0}};
static struct x70_menu_node pictured_table = {.children_18 = pictured_rows, .records_1c = records};
static int projected;
/* A row written for a tree node: on one of stock's pages, and on a page a
 * mod declares (its record names the page's). */
static const struct x70_menu_item declared_page_item = {.label = "DECLARED PAGE"};
static const struct x70_menu_item projected_item = {.label = "PROJECTED", .tree_node = 0x3000};
static const struct x70_menu_item projected_child_item = {
    .label = "PROJECTED", .tree_node = 0x3000, .parent_item = &declared_page_item};
/* The build's table of records; this check writes none of its own. */
const struct x70_menu_item *const FM_projectionRecords[] = {0};
const uint16_t FM_projectionRecordCount = 0;

/* The mod page's opener, when the build wrote its record for a tree node,
 * and how often that row was read. */
static int page_projected, opener_reads;
static const struct x70_menu_item projected_page_item = {.label = "DECLARED", .tree_node = 0x3001};

const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int raw)
{
    if (node == &setup && raw == 1 && projected)
        return projected == 2 ? &projected_child_item : &projected_item;
    if (node == &item_page && raw == 1) return &item_value_item;
    return node == &setup && raw == 6 && page_projected ? &projected_page_item : 0;
}

/* lib/menu/rows, for the table above. */
int x70_menu_node_raw_row(const struct x70_menu_node *node, unsigned int raw,
                          struct x70_menu_row *row)
{
    unsigned int at;
    if (node == &setup && raw == 6 && page_projected) ++opener_reads;
    for (at = 0; at <= raw; ++at)
        if (node->children_18[at].key == END) return -1;
    *row = (struct x70_menu_row){.parent = node, .child = node->children_18[raw].node,
        .node = node->children_18[raw].node, .key = (unsigned int)node->children_18[raw].key,
        .raw = (unsigned short)raw, .label = 100u + raw, .kind = X70_MENU_ROW_CHOICE};
    if (row->node) row->kind = X70_MENU_ROW_PAGE;
    if (node == &shooting) row->kind = X70_MENU_ROW_COMMAND;
    /* SET-UP's second row is a value row, and one of its nodes is anchored. */
    if (node == &setup && raw == 1) row->kind = X70_MENU_ROW_CHOICE;
    /* The page's second row is a mod's hand-written value row. */
    if (node == &item_page && raw == 1) { row->kind = X70_MENU_ROW_CHOICE; row->item = &item_value_item; }
    if (node == &sound) row->kind = raw ? X70_MENU_ROW_COMMAND : X70_MENU_ROW_HEADING;
    if (node == &sound && raw == 0) row->label_text = "ALERTS";
    /* Two rows a mod relabeled with its own text resources. */
    if (node == &setup && raw == 4) {
        row->kind = X70_MENU_ROW_CHOICE;
        row->label = 0x1000u;
        if (with_choice) row->choice = &stock_choice;
        if (pictured) row->child = &pictured_table;
    }
    if (node == &setup && raw == 5) { row->kind = X70_MENU_ROW_CHOICE; row->label = 0x1001u; }
    /* The same row as a check box that also opens a declared page several
     * rows share (a custom aspect ratio's row). */
    if (node == &setup && raw == 5 && boxed) {
        row->kind = X70_MENU_ROW_PAGE;
        row->node = &shared;
        row->child = 0;
        row->item = &boxed_item;
        row->flags = X70_MENU_ROW_CHECKBOX | X70_MENU_ROW_DECLARED_PAGE;
        row->label_text = "2:1";
    }
    /* A page a mod's item opens: its rows are the item's children. */
    if (node == &setup && raw == 6) {
        row->kind = X70_MENU_ROW_PAGE;
        row->node = row->child = &item_page;
        row->item = page_projected ? &projected_page_item : &item_page_item;
        row->label = 0x1002u;
    }
    /* A row to a page whose table the build never wrote. */
    if (node == &setup && raw == 7) {
        row->kind = X70_MENU_ROW_PAGE;
        row->node = row->child = &broken_page;
        row->label = 0x1003u;
    }
    /* SOUND's second row opens the shared page. */
    if (node == &sound && raw == 1) {
        row->kind = X70_MENU_ROW_PAGE;
        row->node = &shared;
        row->label_text = "SHARED";
    }
    /* SET-UP's second row can be one the build wrote for a tree node. */
    if (node == &setup && raw == 1 && projected)
        row->item = projected == 2 ? &projected_child_item : &projected_item;
    if ((node == &setup && raw == 2) || (node == &setup && raw == 0 && sound_hidden)) {
        /* A hidden row has no label, and still says what kind it is. */
        row->label = 0;
        row->status = 3;
        return 0;
    }
    return 1;
}

/* lib/menu: declarations, which this table has none of. */
unsigned int x70_menu_item_value_resource(const struct x70_menu_item *item)
{ (void)item; return 0; }
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{ (void)item; return 0; }
/* How often a declared page was presented and ended. */
static int presents, ends;
int x70_menu_page_present(const struct x70_menu_item *opener) { (void)opener; ++presents; return 0; }
int x70_menu_page_present_end(const struct x70_menu_item *opener) { (void)opener; ++ends; return 0; }
unsigned int x70_menu_artwork_icon(const struct x70_menu_item *item, int option, unsigned int role)
{
    (void)item; (void)option; (void)role;
    return 0;
}

int x70_menu_root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                       unsigned int capacity)
{
    (void)capacity;
    tabs[0] = (struct x70_menu_tab){.root = root, .title = 200u, .tab_vector = 0x77u};
    return 1;
}

/* lib/resources: stock's text for a text id. */
/* What stock's choice says the one row with a setting's action holds. */
unsigned int action_current(const struct fujimod_action *action) { (void)action; return choice_holds; }

/* The compact form stock's row shows for the option it holds. */
unsigned int x70_menu_row_value_resource(const struct x70_menu_row *row, unsigned int key)
{ return row->child == &pictured_table ? 0 : 0x700u + key; }

/* The pictured table lists keys 0 and 1, with no caption or artwork. */
int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{ return node == &pictured_table && key < 2 ? (int)key : -1; }
unsigned int x70_menu_node_option_artwork(const struct x70_menu_node *node, unsigned int key)
{ (void)node; (void)key; return 0; }
void x70_menu_node_option_caption(const struct x70_menu_node *node, unsigned int key,
                                  int omit_icon, char *out, unsigned int capacity)
{ (void)node; (void)key; (void)omit_icon; (void)capacity; out[0] = 0; }
/* The setting's action names its options by their level. */
void action_caption(const struct fujimod_action *action, unsigned int key, char *out,
                    unsigned int capacity)
{
    (void)action; (void)capacity;
    out[0] = key < 10 ? (char)('0' + key) : 0;
    out[1] = 0;
}

int FM_StockResources_text(FM_StockResource handle, char *utf8, unsigned int capacity,
                           unsigned int *bytes)
{
    /* Stock's text for row 101 begins with its icon glyph, U+F02F. */
    const char *text = handle == 101u ? "\xef\x80\xaf" "QUALITY" :
        handle == 0x2000u ? "AE-L" : handle == 100u ? "SOUND SET-UP" :
        handle == 200u ? "SET-UP" : handle == 0x1001u ? "\xef\x88\x87" : "ROW";
    unsigned int length = (unsigned int)strlen(text) + 1;
    *bytes = length;
    if (capacity < length) return -1;
    memcpy(utf8, text, length);
    return 1;
}

/* lib/resources: two text resources stock draws beside their labels. 0x1000
 * carries an icon resource, and 0x1001 names a stock glyph in its text. */
const struct x70_text_resource *x70_text_view(x70_resource_id resource, struct x70_text_view *view)
{
    static const struct x70_text_resource with_icon = {
        .magic = X70_TEXT_RESOURCE_MAGIC, .icon = 0xff00042au};
    static const struct x70_text_resource with_glyph = {.magic = X70_TEXT_RESOURCE_MAGIC};
    static const struct x70_text_resource value = {.magic = X70_TEXT_RESOURCE_MAGIC};
    (void)view;
    return resource == 0x1000u ? &with_icon : resource == 0x1001u ? &with_glyph :
        resource == 0x2000u ? &value : 0;
}
int x70_text_id(x70_resource_id resource)
{
    return x70_text_view(resource, 0) != 0;
}
const struct x70_bitmap_text_icon *x70_bitmap_text_icon(unsigned int resource)
{ (void)resource; return 0; }
const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int resource)
{ (void)resource; return 0; }

/* The body's anchor mapping: SOUND stands in for SCREEN SET-UP, and there is
 * no playback menu. */
const struct x70_menu_node *FM_StockMenu_anchor(FM_StockMenuPlace anchor)
{
    return anchor == FM_STOCK_MENU_PLACE_SHOOTING ? &shooting : anchor == FM_STOCK_MENU_PLACE_SETUP ? &setup :
        anchor == FM_STOCK_MENU_PLACE_SCREEN_SETUP ? &sound :
        anchor == FM_STOCK_MENU_PLACE_SHADOW_TONE ? &value_row : 0;
}

int FM_StockMenu_anchorKey(FM_StockMenuPlace anchor, const struct x70_menu_node **page,
                           unsigned int *key)
{
    if (anchor != FM_STOCK_MENU_PLACE_WIRELESS_COMMUNICATION) return 0;
    *page = &shooting;
    *key = 1;
    return 1;
}

UTEST(stock_menu, an_anchored_command_has_no_child_table)
{
    struct FM_MenuNode node;
    const struct x70_menu_node *parent;
    unsigned int raw;
    FM_MenuId page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING);
    FM_MenuId command = FM_Menu_placeId(FM_STOCK_MENU_PLACE_WIRELESS_COMMUNICATION);

    FM_StockMenu_boot();
    EXPECT_EQ(command, FM_Menu_getChildId(page, 0));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(command, &node));
    EXPECT_EQ(FM_MenuKind_COMMAND, node.kind);
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 1), node.action);
    EXPECT_EQ(page, FM_Menu_getParentId(command));
    ASSERT_TRUE(FM_StockMenu_nativeRow(command, &parent, &raw));
    EXPECT_TRUE(parent == &shooting);
    EXPECT_EQ(0u, raw);
}

static int hide_shooting;
int FM_StockMenu_topHidden(FM_StockMenuPlace anchor)
{ return hide_shooting && anchor == FM_STOCK_MENU_PLACE_SHOOTING; }

UTEST(stock_menu, tree)
{
    struct FM_MenuNode node;
    FM_MenuId root, page, sound_id;
    const struct x70_menu_node *parent;
    unsigned int raw;

    FM_StockMenu_boot();
    root = FM_Menu_getRootId();
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(root, &node));
    EXPECT_EQ(2, node.child_count);
    page = FM_Menu_getChildId(root, 1);
    EXPECT_EQ(FM_StockMenu_id(&setup), page);
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), page);
    EXPECT_EQ(root, FM_Menu_getParentId(page));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(page, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(8, node.child_count);
    /* A top-level menu has the title and artwork of its tab. */
    EXPECT_STREQ("SET-UP", node.label.utf8);
    EXPECT_EQ(0x77u, node.icon.value);

    /* The first row to SOUND owns it and carries the page's own id. */
    sound_id = FM_Menu_getChildId(page, 0);
    EXPECT_EQ(FM_StockMenu_id(&sound), sound_id);
    /* A stock node that is an anchor has the anchor's id. */
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SCREEN_SETUP), sound_id);
    EXPECT_EQ(page, FM_Menu_getParentId(sound_id));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(sound_id, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(2, node.child_count);
    EXPECT_EQ(100u, node.label.resource);
    EXPECT_STREQ("SOUND SET-UP", node.label.utf8);   /* the provider resolved its text id */
    ASSERT_TRUE(FM_StockMenu_nativeRow(sound_id, &parent, &raw));
    EXPECT_TRUE(parent == &setup);
    EXPECT_EQ(0u, raw);

    /* A value row that is an anchor carries the anchor's id, but names its
     * action by the row's page/raw id; with no action provider registered
     * it reads as disabled. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 1, &node));
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHADOW_TONE), node.id);
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 2), node.action);
    EXPECT_EQ(FM_MenuStatus_DISABLED, node.status);
    /* Its label is stock's text after the icon glyph, which is its icon. */
    EXPECT_STREQ("QUALITY", node.label.utf8);
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0xf02fu, node.icon.value);
    EXPECT_EQ(page, FM_Menu_getParentId(node.id));
    ASSERT_TRUE(FM_StockMenu_nativeRow(node.id, &parent, &raw));
    EXPECT_TRUE(parent == &setup);
    EXPECT_EQ(1u, raw);

    /* Its neighbors keep their page/raw ids. */
    EXPECT_EQ(sound_id, FM_Menu_getChildId(page, 0));
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 3), FM_Menu_getChildId(page, 2));

    /* A hidden row keeps its place in the page. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 2, &node));
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);

    /* The second row to SOUND is a link to it. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 3, &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(sound_id, node.target);
    EXPECT_EQ(0, node.child_count);
    EXPECT_EQ(page, FM_Menu_getParentId(node.id));

    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(sound_id, 0, &node));
    EXPECT_EQ(FM_MenuKind_INFO, node.kind);
    EXPECT_STREQ("ALERTS", node.label.utf8);
    /* A row that opens a page no table lists is a link, and the page has
     * the name of the link that reached it. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(sound_id, 1, &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(FM_StockMenu_id(&shared), node.target);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(node.target, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_STREQ("SHARED", node.label.utf8);
    EXPECT_EQ(1, node.child_count);

    /* A page whose row is hidden keeps its id, its place and its parent. */
    sound_hidden = 1;
    EXPECT_EQ(sound_id, FM_Menu_getChildId(page, 0));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(sound_id, &node));
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(page, FM_Menu_getParentId(sound_id));
    sound_hidden = 0;

    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(page, 8));
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getNode(FM_Id_make(FM_Id_number(page), 9), &node));
    /* The row that owns SOUND has no second id. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getNode(FM_Id_make(FM_Id_number(page), 1), &node));
}

/* Choice option keys use the stock table's readable child page as their
 * target; a value row and a key without a table entry have no target. */
UTEST(stock_menu, choice_option_pages_come_from_the_option_table)
{
    struct FM_MenuNode node;
    FM_MenuId shared_row;

    FM_StockMenu_boot();
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SCREEN_SETUP), FM_StockMenu_optionPage(&setup, 1));
    EXPECT_EQ(0u, FM_StockMenu_optionPage(&setup, 2));
    shared_row = FM_StockMenu_optionPage(&setup, 4);
    EXPECT_EQ(FM_StockMenu_rowId(&setup, 3), shared_row);
    EXPECT_TRUE(shared_row != FM_StockMenu_optionPage(&setup, 1));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(shared_row, &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(FM_StockMenu_id(&sound), node.target);
    EXPECT_EQ(103u, node.label.resource);
    EXPECT_STREQ("ROW", node.label.utf8);
    EXPECT_EQ(0u, FM_StockMenu_optionPage(&setup, 8));
    EXPECT_EQ(0u, FM_StockMenu_optionPage(&setup, 99));
}

/* A stock row a mod relabeled with a lib/resources text resource keeps the
 * icon stock draws beside that resource: its icon resource, or the glyph its
 * text begins with (HIGH ISO NR and TONE CURVE). */
UTEST(stock_menu, a_relabelled_row_keeps_its_text_resource_icon)
{
    struct FM_MenuNode node;
    FM_MenuId page;
    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(FM_IconKind_ARTWORK, node.icon.kind);
    EXPECT_EQ(0xff00042au, node.icon.value);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 5, &node));
    EXPECT_EQ(FM_IconKind_GLYPH, node.icon.kind);
    EXPECT_EQ(0xf207u, node.icon.value);
}

/* A page whose rows are a mod item's children lists them, and a page whose
 * table was never built lists none: the reader refuses an address that is
 * not a word instead of scanning it to ROW_LIMIT. */
UTEST(stock_menu, a_page_of_mod_items_lists_its_rows)
{
    struct FM_MenuNode node;
    FM_MenuId page, row;

    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 6, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(3, node.child_count);
    row = FM_Menu_getChildId(node.id, 2);
    ASSERT_TRUE(row != FM_MENU_NONE);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(row, &node));
    EXPECT_EQ(3u, node.id >> 16);

    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 7, &node));
    EXPECT_EQ(0, node.child_count);
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(node.id, 0));
}

/* A hand-written row shows the value it draws itself: the resource it
 * names, so a consumer shows stock's short form rather than guessing one
 * from the row's action. */
/* The row's action, for the one row that has a setting's choice. */
static enum FM_Result held_get(void *self, FM_ActionId id, struct FM_Action *out)
{
    (void)self; (void)id;
    if (!with_choice) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->enabled = true;
    out->current = action_holds;
    return FM_Result_DONE;
}
static enum FM_Result held_option(void *self, FM_ActionId id, int index, struct FM_ActionOption *out)
{ (void)self; (void)id; (void)index; (void)out; return FM_Result_REJECTED; }
static enum FM_Result held_change(void *self, FM_ActionId id, uint32_t key)
{ (void)self; (void)id; (void)key; return FM_Result_REJECTED; }

/* A row shows the compact form of the option it holds. An option a mod
 * added to the row's table is outside what stock's choice lists, and the
 * row's action says which it is. */
UTEST(stock_menu, a_row_shows_the_compact_form_of_an_option_a_mod_added)
{
    static const struct FM_ActionProvider held = {held_get, held_option, held_change, held_change, 0};
    static int registered;
    struct FM_MenuNode node;
    FM_MenuId page;
    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    if (!registered) {
        ASSERT_EQ(FM_Result_DONE, FM_Action_registerProvider(&held, FM_Id_number(page), FM_Id_number(page)));
        registered = 1;
    }
    with_choice = 1;
    choice_holds = 3;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(0x703u, node.value.resource);
    /* Stock's choice does not list what the setting holds. */
    choice_holds = ACTION_VALUE_NONE;
    action_holds = 6;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(0x706u, node.value.resource);
    /* Neither knows: the row shows no value. */
    action_holds = FM_ACTION_NONE;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(0u, node.value.resource);
    with_choice = 0;
    choice_holds = 0;
}

/* A row whose options stock draws itself shows the option the setting
 * holds by its action's name for it. */
UTEST(stock_menu, a_pictured_options_row_shows_its_actions_caption)
{
    struct FM_MenuNode node;
    FM_MenuId page;
    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    with_choice = 1;
    pictured = 1;
    choice_holds = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(0u, node.value.resource);
    EXPECT_STREQ("1", node.value.utf8);
    choice_holds = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_STREQ("0", node.value.utf8);
    /* A key the table does not list draws nothing. */
    choice_holds = 5;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(FM_TEXT_EMPTY, node.value.resource);
    EXPECT_STREQ("", node.value.utf8);
    pictured = 0;
    with_choice = 0;
    choice_holds = 0;
}

UTEST(stock_menu, a_hand_written_rows_value_resource_is_its_value)
{
    struct FM_MenuNode node;
    FM_MenuId row;

    FM_StockMenu_boot();
    row = FM_Menu_getChildId(FM_StockMenu_id(&item_page), 1);
    ASSERT_TRUE(row != FM_MENU_NONE);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(row, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    EXPECT_EQ(0x2000u, node.value.resource);
    EXPECT_STREQ("AE-L", node.value.utf8);
}

/* The body page of a declared page is read for its rows only. Its opener's
 * record asks the tree about the declared page, and the tree asks for this
 * page: reading the opener's row here would never end. */
UTEST(stock_menu, a_declared_pages_body_is_read_without_its_openers_row)
{
    struct FM_MenuNode node;
    FM_MenuId body;

    FM_StockMenu_boot();
    body = FM_Menu_getChildId(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 6);
    ASSERT_TRUE(body != FM_MENU_NONE);
    page_projected = 1;
    opener_reads = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(body, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(3, node.child_count);
    EXPECT_EQ(0, opener_reads);
    /* On stock's page the record's row is the declared page: the tree
     * lists it where the page that holds its record has it. */
    EXPECT_EQ((FM_MenuId)0x3001, FM_Menu_getChildId(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 6));
    page_projected = 0;
}

/* A row the build wrote for a node of the menu tree answers that node's id,
 * on one of stock's own pages and on a page a mod declares, and a
 * hand-written row beside it answers its own; the page lists them in key
 * order. */
UTEST(stock_menu, a_projected_row_is_listed_as_its_node)
{
    FM_MenuId page, row;
    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    row = FM_Menu_getChildId(page, 1);
    EXPECT_EQ(FM_StockMenu_id(&sound), FM_Menu_getChildId(page, 0));
    EXPECT_EQ(row, FM_Menu_getChildId(page, 1));
    projected = 1;
    EXPECT_EQ((FM_MenuId)0x3000, FM_Menu_getChildId(page, 1));
    projected = 2;
    EXPECT_EQ(FM_StockMenu_id(&sound), FM_Menu_getChildId(page, 0));
    EXPECT_EQ((FM_MenuId)0x3000, FM_Menu_getChildId(page, 1));
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 3), FM_Menu_getChildId(page, 2));
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 4), FM_Menu_getChildId(page, 3));
    projected = 0;
    EXPECT_EQ(row, FM_Menu_getChildId(page, 1));
}

/* A check box that also opens a declared page is a value: its action says
 * when the page is asked for. Entered then, which presents the page, the
 * row is the link to it until it is left. */
UTEST(stock_menu, a_checkbox_entered_for_its_page_is_the_link_to_it)
{
    struct FM_MenuNode node;
    FM_MenuId page, row;

    FM_StockMenu_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    boxed = 1;
    presents = ends = 0;
    row = FM_Menu_getChildId(page, 5);
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 6), row);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(row, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    EXPECT_EQ(row, node.action);

    FM_Menu_enter(row);
    EXPECT_EQ(1, presents);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(row, &node));
    EXPECT_EQ(FM_MenuKind_LINK, node.kind);
    EXPECT_EQ(FM_StockMenu_id(&shared), node.target);
    EXPECT_STREQ("2:1", node.label.utf8);
    /* The page has the name of the row that was read to reach it. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(node.target, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(1, node.child_count);
    EXPECT_STREQ("2:1", node.label.utf8);

    FM_Menu_leave(row);
    EXPECT_EQ(1, ends);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(row, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    boxed = 0;
}

UTEST(stock_menu, top_level_mode)
{
    struct FM_MenuNode node;
    FM_MenuId root, shooting_id, setup_id;

    FM_StockMenu_boot();
    root = FM_Menu_getRootId();
    shooting_id = FM_Menu_getChildId(root, 0);
    setup_id = FM_Menu_getChildId(root, 1);
    hide_shooting = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(root, &node));
    EXPECT_EQ(2, node.child_count);
    EXPECT_EQ(shooting_id, FM_Menu_getChildId(root, 0));
    EXPECT_EQ(setup_id, FM_Menu_getChildId(root, 1));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(shooting_id, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(FM_MenuStatus_HIDDEN, node.status);
    EXPECT_EQ(1, node.child_count);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(setup_id, &node));
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    hide_shooting = 0;
}

UTEST(stock_menu, conforms)
{
    FM_StockMenu_boot();
    EXPECT_EQ(FM_MenuConformance_OK, FM_Menu_checkRegistered());
}

UTEST_MAIN()
