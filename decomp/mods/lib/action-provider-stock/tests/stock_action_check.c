/* The stock action provider over a small table: a setting lists its own
 * table's options and commits through stock's menu apply with the body's
 * effects, a declaration's checkbox is a toggle, and a screen stock draws
 * itself is a page with no action. */
#include "fm_stock_action.h"
#include "fm_stock_menu_native.h"
#include "fujimod_actions.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_bitmaps.h"
#include "fm_stock_resources.h"
#include "fm_action_declare.h"
#include "../../resources/qfn-stock/stock_actions.h"
#include "utest.h"
#include <string.h>

enum { END = X70_MENU_CHILD_END_KEY, QUALITY = 7 };
static struct x70_menu_record records[4];
static struct x70_menu_node setup, quality;
static struct x70_menu_node option_page;
static struct x70_menu_child option_page_rows[] = {{1, 0}, {END, 0}};
static struct x70_menu_child quality_rows[] = {{0, 0}, {1, 0}, {2, &option_page}, {END, 0}};
static struct x70_menu_child setup_rows[] = {{1, &quality}, {2, 0}, {3, 0}, {4, 0}, {5, 0},
                                            {6, 0}, {7, 0}, {END, 0}};
static struct x70_menu_node setup = {.children_18 = setup_rows, .records_1c = records};
static struct x70_menu_node quality = {.parent_14 = &setup, .children_18 = quality_rows,
                                       .records_1c = records};
static struct x70_menu_node option_page = {.children_18 = option_page_rows,
                                           .records_1c = records};

const struct fujimod_action_ops qfn_stock_action_ops;
static unsigned int held = 1, applied_key = 99, applied_setting, effects, emitted, toggles;
static int checked, held_by_other;

static int binding_has_no_key;
unsigned int qfn_stock_current(const struct qfn_stock_action *action)
{ (void)action; return binding_has_no_key ? ACTION_VALUE_NONE : held; }
static const struct qfn_stock_action quality_action = {
    .action = {&qfn_stock_action_ops}, .setting = QUALITY, .current = qfn_stock_current,
    .popup_children = quality_rows, .popup_records = records};

static int toggle(const struct x70_menu_item *item, int key)
{ (void)item; if (key == 0x10) { checked = !checked; ++toggles; } return 0; }
static struct x70_menu_item checkbox = {.activate = toggle};
/* A check box that is the row of a page for now (a custom aspect ratio):
 * its activation asks for the page and changes nothing. */
static int page_asked;
static unsigned int page_asks;
static int asks_page(const struct x70_menu_item *item, int key)
{ (void)item; (void)key; ++page_asks; return -1; }
static struct x70_menu_item ratio = {.activate = asks_page};
static int option_caption_omit_icon;
/* Option 1's record names nothing, as MIC LEVEL ADJUSTMENT's do. */
static int pictured;
static struct x70_menu_item command;
/* A declaration with choices of its own: MENU STYLE's theme swatches. */
static struct x70_menu_item theme;
static unsigned int asked_key;

/* No row here is a record the build wrote for a tree node. */
const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int raw)
{
    (void)node;
    (void)raw;
    return 0;
}

/* lib/menu-tree's projection table; this check writes no records. */
const struct x70_menu_item *const FM_projectionRecords[] = {0};
const uint16_t FM_projectionRecordCount = 0;
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{ (void)item; return 0; }

int x70_menu_node_raw_row(const struct x70_menu_node *node, unsigned int raw,
                          struct x70_menu_row *row)
{
    unsigned int at;
    for (at = 0; at <= raw; ++at)
        if (node->children_18[at].key == END) return -1;
    *row = (struct x70_menu_row){.parent = node, .child = node->children_18[raw].node,
        .node = node->children_18[raw].node, .key = (unsigned int)node->children_18[raw].key,
        .raw = (unsigned short)raw, .label = 100u + raw, .kind = X70_MENU_ROW_CHOICE};
    if (node != &setup) return 1;
    if (raw == 0) { row->choice = &quality_action.action; row->setting = QUALITY; }
    if (raw == 1) row->kind = X70_MENU_ROW_NATIVE;
    if (raw == 2) {
        row->kind = X70_MENU_ROW_COMMAND;
        row->item = page_asked ? &ratio : &checkbox;
        row->flags = X70_MENU_ROW_CHECKBOX | (checked ? X70_MENU_ROW_CHECKED : 0) |
            (page_asked ? X70_MENU_ROW_DECLARED_PAGE : 0);
    }
    if (raw == 3) row->status = 2;
    if (raw == 4) { row->kind = X70_MENU_ROW_COMMAND; row->item = &command; }
    if (raw == 5) row->kind = X70_MENU_ROW_NATIVE;   /* the body answers this one */
    if (raw == 6) {
        row->kind = X70_MENU_ROW_CHOICE;
        row->item = &theme;
        row->flags = X70_MENU_ROW_ITEM_CHOICES;
    }
    if (raw == 0 && held_by_other) row->flags |= X70_MENU_ROW_HELD;
    return 1;
}

unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{ return node == &quality ? QUALITY : 0; }
static unsigned int option_count_reads;
unsigned int x70_menu_node_option_count(const struct x70_menu_node *node)
{ (void)node; ++option_count_reads; return 3; }
unsigned int x70_menu_node_option_key(const struct x70_menu_node *node, unsigned int index)
{ (void)node; return index < 3 ? index : ACTION_VALUE_NONE; }
int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{ (void)node; return key < 3 ? (int)key : -1; }
void x70_menu_node_option_caption(const struct x70_menu_node *node, unsigned int key,
                                  int omit_icon, char *out, unsigned int capacity)
{
    static const char *const names[] = {
        ("\xef\x84\x94" "FINE"), "\xef\x84\x95", ("\xef\x84\x96" "RAW")};
    const char *name;
    (void)node;
    option_caption_omit_icon = omit_icon;
    name = pictured && key == 1 ? "" :
        names[key] + (omit_icon && (unsigned char)names[key][0] == 0xef ? 3 : 0);
    if (!capacity) return;
    strncpy(out, name, capacity - 1);
    out[capacity - 1] = 0;
}
unsigned int x70_menu_node_option_artwork(const struct x70_menu_node *node, unsigned int key)
{ (void)node; return key < 2 && !(pictured && key == 1) ? 0xf094u + key : 0; }
/* A mod's own artwork (X70_BITMAP_RESOURCE) in the Q record of an added
 * choice, or 0; its id is an address, not a stock text or artwork id. */
#define MOD_BITMAP 0x00412340u
static unsigned int q_bitmap;
/* The Q menu's tile artwork for a stock setting's value: RAW has one where
 * the table's own record has none, and the table's own artwork still wins. */
unsigned int FM_StockAction_qChoiceArtwork(unsigned int setting, unsigned int key)
{
    if (setting != (unsigned int)QUALITY) return 0;
    if (key == 2 && q_bitmap) return q_bitmap;
    return key == 0 ? 0x301u : key == 2 ? 0x300u : 0u;
}
/* The artwork the mod that added a choice declares for it, or 0. */
static unsigned int declared_artwork;
unsigned int x70_stock_choice_artwork(unsigned int setting, unsigned int key)
{ return setting == (unsigned int)QUALITY && key == 2 ? declared_artwork : 0; }
static unsigned int declared_height;
unsigned int x70_stock_choice_artwork_height(unsigned int setting, unsigned int key)
{ return setting == (unsigned int)QUALITY && key == 2 ? declared_height : 0; }
const char *x70_resources_option_description(unsigned int setting, unsigned int key)
{
    return setting == QUALITY && key == 0 ? "Fine JPEG" : 0;
}
/* RAW is unavailable now. */
int ui_setting_availability(unsigned int setting, unsigned int key)
{ (void)setting; return key == 2 ? 2 : 0; }
/* Whether the row's own option of its page's setting was committed since the
 * last table commit, and so ahead of this one. */
static unsigned int page_selected, page_selected_first, unbound;
int FM_StockAction_selectPageOption(const struct x70_menu_row *row) { (void)row; page_selected = 1; return 1; }
void qfn_stock_menu_apply(const struct qfn_stock_action *action, unsigned int key)
{ applied_setting = action->setting; applied_key = key; held = key; page_selected_first = page_selected; page_selected = 0; }
unsigned int qfn_stock_menu_current(const struct qfn_stock_action *action) { (void)action; return held; }
void FM_StockAction_applied(const struct x70_menu_row *row, unsigned int setting,
                            unsigned int key)
{ (void)row; (void)key; if (setting == QUALITY) ++effects; }
void FM_MenuChanged_emit(void) { ++emitted; }
/* What holds a held setting: stock's artwork for it. */
unsigned int x70_setting_constraint_reason(unsigned int id, unsigned int key)
{ (void)id; (void)key; return 0x99u; }

/* Not reached by this table. */
unsigned int action_count(const struct fujimod_action *action) { (void)action; return 0; }
unsigned int action_key(const struct fujimod_action *action, unsigned int index)
{ (void)action; (void)index; return ACTION_VALUE_NONE; }
unsigned int action_current(const struct fujimod_action *action)
{ return action == &quality_action.action ? qfn_stock_current(&quality_action) : ACTION_VALUE_NONE; }
int action_allowed(const struct fujimod_action *action, unsigned int key)
{ (void)action; (void)key; return 0; }
int action_apply(const struct fujimod_action *action, unsigned int key)
{ (void)action; (void)key; return 0; }
void action_caption(const struct fujimod_action *action, unsigned int key, char *out,
                    unsigned int capacity)
{
    (void)capacity;
    out[0] = action == &quality_action.action && key < 10 ? (char)('0' + key) : 0;
    out[1] = 0;
}
unsigned int action_artwork(const struct fujimod_action *action, unsigned int key)
{ (void)action; (void)key; return 0; }
unsigned int x70_menu_item_choice_count(const struct x70_menu_item *item)
{ return item == &theme ? 2u : 0u; }
unsigned int x70_menu_item_choice_current(const struct x70_menu_item *item)
{ (void)item; return ACTION_VALUE_NONE; }
const char *x70_menu_item_choice_label(const struct x70_menu_item *item, unsigned int index)
{
    static const char *const themes[] = {"FUJIMOD", "STOCK"};
    return item == &theme && index < 2 ? themes[index] : 0;
}
/* lib/menu: the caption resource each declared choice names. */
unsigned int x70_menu_choice_resource(const struct x70_menu_item *item, unsigned int index)
{ return item == &theme && index < 2 ? 0x300u + index : 0; }
unsigned int x70_menu_choice_bitmap(const struct x70_menu_item *item, unsigned int index)
{ (void)item; (void)index; return 0; }
unsigned int x70_menu_item_value_resource(const struct x70_menu_item *item)
{ (void)item; return 0; }
/* A row's own activation runs and answers as lib/menu reads it: -1 asks
 * for the row's page. The command row has none and asks for BACK, as a row
 * that leaves its page does. */
enum x70_menu_activation x70_menu_activate(const struct x70_menu_item *row, unsigned int *key)
{
    if (row->activate)
        return row->activate(row, 0x10) < 0 ? X70_MENU_ACTIVATION_OPEN : X70_MENU_ACTIVATION_DONE;
    *key = 9;
    return X70_MENU_ACTIVATION_KEY;
}
int x70_menu_page_present(const struct x70_menu_item *opener) { (void)opener; return 0; }
int x70_menu_page_present_end(const struct x70_menu_item *opener) { (void)opener; return 0; }
unsigned int x70_menu_artwork_icon(const struct x70_menu_item *item, int option, unsigned int role)
{
    (void)item; (void)option; (void)role;
    return 0;
}
/* lib/resources resolves a caption named by resource; none is asked here. */
const char *x70_resource_caption(unsigned int resource, int omit_icon)
{
    (void)resource;
    (void)omit_icon;
    return 0;
}
struct FM_NativeSettingsTicket;
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket) { (void)file; (void)ticket; }
/* The compact form stock's row shows for the option it holds. */
unsigned int x70_menu_row_value_resource(const struct x70_menu_row *row, unsigned int key)
{ (void)row; return 0x700u + key; }

/* lib/stock-resources: the camera shows its menus in Simplified Chinese
 * (BKUP_LANGUAGE value 5, plus one). */
unsigned int FM_StockResources_language(void) { return 6u; }

int FM_StockResources_text(FM_StockResource handle, char *utf8, unsigned int capacity,
                           unsigned int *bytes)
{
    const char *text = handle == 100u ? "IMAGE QUALITY" :
        handle == 0x300u ? "\xef\x8c\x81" : handle == 0x301u ? "\xef\x8c\x82" : "ROW";
    unsigned int length = (unsigned int)strlen(text) + 1;
    *bytes = length;
    if (capacity < length) return -1;
    memcpy(utf8, text, length);
    return 1;
}
/* lib/resources: no row here is relabeled with a text resource. */
const struct x70_text_resource *x70_text_view(x70_resource_id resource, struct x70_text_view *view)
{ (void)resource; (void)view; return 0; }
int x70_text_id(x70_resource_id resource)
{ (void)resource; return 0; }
const struct x70_bitmap_text_icon *x70_bitmap_text_icon(unsigned int resource)
{ (void)resource; return 0; }
const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int resource)
{
    static const struct x70_bitmap_resource bitmap;
    return resource == MOD_BITMAP ? &bitmap : 0;
}
const struct x70_menu_node *FM_StockMenu_anchor(FM_StockMenuPlace anchor)
{ return anchor == FM_STOCK_MENU_PLACE_SETUP ? &setup : anchor == FM_STOCK_MENU_PLACE_SHADOW_TONE ? &quality : 0; }

int x70_menu_root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                       unsigned int capacity)
{
    (void)capacity;
    tabs[0] = (struct x70_menu_tab){.root = root, .title = 200u, .tab_vector = 0x77u};
    return 1;
}

/* The body steps a level live for row 6: three steps, keys 20 to 22. */
static uint32_t level = 21, previewed = FM_ACTION_NONE;
static uint32_t quality_previewed = FM_ACTION_NONE;

enum FM_SettingId FM_StockAction_setting(const struct x70_menu_row *row)
{
    if (row->parent != &setup || unbound) return FM_Setting_None;
    if (row->raw == 5) return FM_Setting_LcdBrightness;
    return row->raw == 0 ? FM_Setting_ImageQuality : FM_Setting_None;
}

int FM_StockAction_count(const struct x70_menu_row *row, enum FM_SettingId id)
{
    return id == FM_Setting_LcdBrightness ? 3 : 0;
}

bool FM_StockAction_option(const struct x70_menu_row *row, enum FM_SettingId id, int index,
    struct FM_ActionOption *out)
{
    if (id != FM_Setting_LcdBrightness || index < 0 || index > 2) return false;
    out->key = 20u + (uint32_t)index;
    out->allowed = true;
    return true;
}

uint32_t FM_StockAction_current(const struct x70_menu_row *row, enum FM_SettingId id)
{
    return id == FM_Setting_LcdBrightness ? level : FM_ACTION_NONE;
}

bool FM_StockAction_change(const struct x70_menu_row *row, enum FM_SettingId id, uint32_t key, bool commit)
{
    if (id == FM_Setting_ImageQuality) {
        if (commit) qfn_stock_menu_apply(&quality_action, key);
        else quality_previewed = key;
        return true;
    }
    if (id != FM_Setting_LcdBrightness) return false;
    if (commit) level = key;
    else previewed = key;
    return true;
}

static void asked(unsigned int key) { asked_key = key; }
static FM_MenuId opened_row = FM_MENU_NONE;
static void opened(FM_MenuId row) { opened_row = row; }
static const struct FM_StockDisplay covering = {.key = asked, .open = opened};

UTEST(stock_action, a_pictured_table_option_takes_its_setting_caption)
{
    struct FM_MenuNode node;
    struct FM_ActionOption option;
    FM_StockMenu_boot();
    FM_StockAction_boot();
    ASSERT_EQ(FM_Result_DONE,
              FM_Menu_getChildNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 0, &node));
    pictured = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 1, &option));
    EXPECT_STREQ("1", option.caption.utf8);
    EXPECT_EQ(FM_IconKind_NONE, option.artwork.kind);
    /* An option with its own text keeps it. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 0, &option));
    EXPECT_STREQ("FINE", option.caption.utf8);
    pictured = 0;
}

/* ULTRAFINE: an added choice whose caption begins with no icon shows the mod
 * artwork its Q record names, as stock's FINE shows its Q artwork. */
UTEST(stock_action, an_added_choice_shows_its_own_q_artwork)
{
    struct FM_MenuNode node;
    struct FM_ActionOption option;
    FM_StockMenu_boot();
    FM_StockAction_boot();
    ASSERT_EQ(FM_Result_DONE,
              FM_Menu_getChildNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 0, &node));
    q_bitmap = MOD_BITMAP;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 2, &option));
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(MOD_BITMAP, option.artwork.value);
    q_bitmap = 0;
}

/* An added choice whose record holds text draws the artwork its mod
 * declares; a record's own artwork is never replaced. */
UTEST(stock_action, an_added_choice_shows_its_declared_artwork)
{
    struct FM_MenuNode node;
    struct FM_ActionOption option;
    FM_StockMenu_boot();
    FM_StockAction_boot();
    ASSERT_EQ(FM_Result_DONE,
              FM_Menu_getChildNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 0, &node));
    declared_artwork = MOD_BITMAP;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 2, &option));
    EXPECT_EQ(MOD_BITMAP, option.artwork.value);
    EXPECT_EQ(0, option.artwork_height);
    /* The declared height is for the mod's own pictures: stock's have a margin. */
    declared_height = 25;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 2, &option));
    EXPECT_EQ(25, option.artwork_height);
    declared_artwork = 0xf02fu;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 2, &option));
    EXPECT_EQ(0xf02fu, option.artwork.value);
    EXPECT_EQ(0, option.artwork_height);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 0, &option));
    EXPECT_EQ(0xf094u, option.artwork.value);
    declared_artwork = declared_height = 0;
}

UTEST(stock_action, settings_commands_and_screens)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    struct FM_ActionOption option;
    FM_MenuId page;

    FM_StockMenu_boot();
    FM_StockAction_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);

    /* Reading a row's live availability never enumerates its choices. */
    option_count_reads = 0;
    EXPECT_TRUE(FM_Action_isEnabled(FM_Id_make(FM_Id_number(page), 1)));
    held_by_other = 1;
    EXPECT_FALSE(FM_Action_isEnabled(FM_Id_make(FM_Id_number(page), 1)));
    held_by_other = 0;
    EXPECT_TRUE(FM_Action_isEnabled(FM_Id_make(FM_Id_number(page), 1)));
    EXPECT_EQ(0u, option_count_reads);

    /* A setting: the row reads as an enabled value, and its action lists
     * the options of the row's own table. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 0, &node));
    EXPECT_EQ(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHADOW_TONE), node.id);
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    /* The row's action keeps the page/raw id, though its node is anchored. */
    EXPECT_EQ(FM_Id_make(FM_Id_number(page), 1), node.action);
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    EXPECT_EQ(0u, option_count_reads);
    /* The row shows the compact form of the option it holds. */
    EXPECT_EQ(0x701u, node.value.resource);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(FM_ActionKind_CHOICE, action.kind);
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(1u, action.current);
    EXPECT_STREQ("IMAGE QUALITY", action.label.utf8);
    /* A Q/Fn binding can have no combined key for the active crop while
     * the native menu still has a selected size. */
    binding_has_no_key = 1;
    EXPECT_EQ(ACTION_VALUE_NONE, action_current(&quality_action.action));
    EXPECT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(1u, action.current);
    binding_has_no_key = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 0, &option));
    EXPECT_STREQ("FINE", option.caption.utf8);
    EXPECT_STREQ("Fine JPEG", option.description.utf8);
    EXPECT_EQ(1, option_caption_omit_icon);
    EXPECT_TRUE(option.allowed);
    EXPECT_EQ(0u, option.opens);
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0xf094u, option.artwork.value);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 1, &option));
    EXPECT_TRUE(option.description.utf8 == 0);
    EXPECT_STREQ("", option.caption.utf8);
    EXPECT_EQ(1, option_caption_omit_icon);
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0xf095u, option.artwork.value);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, -1, &option));
    EXPECT_EQ(2u, option.key);
    EXPECT_EQ(FM_StockMenu_rowId(&quality, 2), option.opens);
    EXPECT_FALSE(option.allowed);
    /* The table's RAW record has no artwork; the Q menu's tile does. */
    EXPECT_STREQ("RAW", option.caption.utf8);
    EXPECT_EQ(1, option_caption_omit_icon);
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0xf301u, option.artwork.value);

    /* Applying commits through stock's menu apply, runs the body's effects
     * and raises the change event. An unavailable option is refused. */
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, 0));
    EXPECT_EQ((unsigned int)QUALITY, applied_setting);
    EXPECT_EQ(0u, applied_key);
    EXPECT_EQ(1u, effects);
    EXPECT_EQ(1u, emitted);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, 2));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, 9));
    EXPECT_EQ(1u, emitted);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(0u, action.current);

    /* A setting another setting holds is disabled, says what holds it, and
     * refuses an apply. */
    held_by_other = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 0, &node));
    EXPECT_EQ(FM_MenuStatus_DISABLED, node.status);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_FALSE(action.enabled);
    EXPECT_EQ(FM_IconKind_ARTWORK, action.reason_icon.kind);
    EXPECT_EQ(0x99u, action.reason_icon.value);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, 1));
    held_by_other = 0;

    /* A screen stock draws itself is a page that lists nothing, with no
     * action. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 1, &node));
    EXPECT_EQ(FM_MenuKind_PAGE, node.kind);
    EXPECT_EQ(0, node.child_count);
    EXPECT_EQ(FM_MenuStatus_ENABLED, node.status);
    EXPECT_EQ(FM_ACTION_NONE, node.action);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(node.id, &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.id, FM_ACTION_NONE));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(node.id, 0));
    FM_StockAction_setDisplay(&covering);

    /* A declaration's checkbox is a toggle. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 2, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(FM_ActionKind_TOGGLE, action.kind);
    EXPECT_EQ(0u, action.current);
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, 1));
    EXPECT_EQ(1u, toggles);
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, 1));   /* already on */
    EXPECT_EQ(1u, toggles);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(1u, action.current);

    /* A toggle takes one of its two options and nothing else. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, FM_ACTION_NONE));

    /* A declaration's command that asks for a key passes the request on;
     * a command takes no option. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 4, &node));
    EXPECT_EQ(FM_MenuKind_COMMAND, node.kind);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, 1));
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, FM_ACTION_NONE));
    EXPECT_EQ(9u, asked_key);

    /* A setting with native preview and apply keeps its table's options. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 0, &node));
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(node.action, 1));
    EXPECT_EQ(1u, quality_previewed);
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(node.action, FM_ACTION_NONE));
    EXPECT_EQ(FM_ACTION_NONE, quality_previewed);
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, 1));
    EXPECT_EQ(1u, applied_key);

    /* A display level reads as a range and uses the platform's operations. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 5, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(FM_ActionKind_RANGE, action.kind);
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(21u, action.current);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, -1, &option));
    EXPECT_EQ(22u, option.key);
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(node.action, 22));
    EXPECT_EQ(22u, previewed);
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(node.action, FM_ACTION_NONE));
    EXPECT_EQ(FM_ACTION_NONE, previewed);
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, 20));
    EXPECT_EQ(20u, level);

    /* A row stock disables reads as disabled, and its apply is refused. */
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 3, &node));
    EXPECT_EQ(FM_MenuStatus_DISABLED, node.status);
}

/* A declaration's own choices keep the artwork stock's popup draws beside
 * them: the resource each choice names (MENU STYLE, FILM ICONS). */
UTEST(stock_action, a_declared_choice_keeps_its_artwork)
{
    struct FM_MenuNode node;
    struct FM_ActionOption option;
    FM_MenuId page;

    FM_StockMenu_boot();
    FM_StockAction_boot();
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 6, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 0, &option));
    EXPECT_STREQ("FUJIMOD", option.caption.utf8);
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0xf301u, option.artwork.value);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(node.action, 1, &option));
    EXPECT_EQ(0xf302u, option.artwork.value);
}

/* A check box whose activation asks for the page its row opens is not
 * changed: the apply is refused, and whatever covers stock's display is
 * asked to open the row (EDIT ASPECT RATIOS: a preset's row is a check box,
 * a custom ratio's row opens its page). */
UTEST(stock_action, a_checkbox_that_asks_for_its_page_has_its_row_opened)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    FM_MenuId page;

    FM_StockMenu_boot();
    FM_StockAction_boot();
    FM_StockAction_setDisplay(&covering);
    page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
    page_asked = 1;
    page_asks = 0;
    opened_row = FM_MENU_NONE;
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(page, 2, &node));
    EXPECT_EQ(FM_MenuKind_VALUE, node.kind);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(FM_ActionKind_TOGGLE, action.kind);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, action.current ? 0u : 1u));
    EXPECT_EQ(1u, page_asks);
    EXPECT_EQ(node.id, opened_row);
    /* The option it already holds asks for nothing. */
    opened_row = FM_MENU_NONE;
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, action.current));
    EXPECT_EQ(1u, page_asks);
    EXPECT_EQ(FM_MENU_NONE, opened_row);
    /* A check box that only toggles asks for no page. */
    page_asked = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(node.action, &action));
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, action.current ? 0u : 1u));
    EXPECT_EQ(FM_MENU_NONE, opened_row);
}

UTEST(stock_action, translated_text_follows_the_cameras_language)
{
    EXPECT_EQ(6u, FM_Text_language());
}

/* MF ASSIST's FOCUS PEAK HIGHLIGHT: the row is an option of its page's
 * setting and opens the options of another. */
UTEST(stock_action, a_table_option_selects_the_row_it_was_opened_from_first)
{
    struct FM_MenuNode node;
    FM_StockMenu_boot();
    FM_StockAction_boot();
    ASSERT_EQ(FM_Result_DONE,
              FM_Menu_getChildNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 0, &node));
    unbound = 1;
    page_selected = page_selected_first = 0;
    /* A refused option selects nothing. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(node.action, 2));
    EXPECT_EQ(0u, page_selected);
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(node.action, 1));
    EXPECT_EQ(1u, applied_key);
    EXPECT_EQ(1u, page_selected_first);
    unbound = 0;
}

/* Stock keeps the row's option once its table opens, even when BACK then
 * leaves the table without a choice. Reading the row keeps nothing. */
UTEST(stock_action, opening_a_table_selects_the_row_it_is_opened_from)
{
    struct FM_MenuNode node;
    unsigned int before;
    FM_StockMenu_boot();
    FM_StockAction_boot();
    page_selected = 0;
    applied_key = 9;
    before = emitted;
    ASSERT_EQ(FM_Result_DONE,
              FM_Menu_getChildNode(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP), 0, &node));
    EXPECT_EQ(0u, page_selected);
    FM_Menu_enter(node.id);
    EXPECT_EQ(1u, page_selected);
    EXPECT_EQ(before + 1, emitted);
    page_selected = 0;
    FM_Menu_leave(node.id);
    EXPECT_EQ(0u, page_selected);
    EXPECT_EQ(9u, applied_key);
}

UTEST_MAIN()
