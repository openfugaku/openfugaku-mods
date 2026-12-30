/* Each EXR II FUNCTION (Fn) SETTING row reads and commits the assignment
 * for its button through the target's native selector. */
#include "stock_row_fixture.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include "native_state_target.h"
#include "stock_settings_cases.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "x70_stock_menu.h"
#include "fujimod_actions.h"
#include "utest.h"
#include "x70_bitmaps.h"
#include <string.h>

struct x70_menu_node *menu_tree_roots[2];
volatile unsigned char stock_fn_operation;
const unsigned int ui_qfn_fn_buttons_node[8] = {0};

#define FN_SETTING 0x192u
#define OPTIONS 3

static struct x70_menu_node assignment;
static struct x70_menu_child assignment_children[1];
static struct x70_menu_record assignment_records[OPTIONS];
static struct x70_menu_row fn[8], elsewhere;
static unsigned int hidden, disabled;
static unsigned int disabled_for_button[8];

static const unsigned int option_keys[OPTIONS] = {4, 6, 9};
static const char *const option_names[OPTIONS] = {"FOUR", "SIX", ("\xef\x84\x95" "NINE")};
static const unsigned int opening_slots[8] = {4, 6, 9, 4, 9, 6, 4, 6};
static unsigned int slot_current[8];
static unsigned int applied_setting, applied_key, applied_operation;
static unsigned int operations_read[8], operations_read_count;
static int swaps;
static int option_caption_omit_icon;

unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{
    return node == &assignment ? FN_SETTING : 0;
}

static int option_index(unsigned int key)
{
    int index;
    for (index = 0; index < OPTIONS; ++index)
        if (option_keys[index] == key) return index;
    return -1;
}

int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{
    const int index = option_index(key);
    (void)node;
    return index < 0 || (hidden & (1u << index)) ? -1 : index;
}

unsigned int x70_menu_node_option_key(const struct x70_menu_node *node, unsigned int index)
{
    unsigned int shown = 0;
    (void)node;
    for (unsigned int option = 0; option < OPTIONS; ++option)
        if (!(hidden & (1u << option)) && shown++ == index)
            return option_keys[option];
    return ACTION_VALUE_NONE;
}

unsigned int x70_menu_node_option_count(const struct x70_menu_node *node)
{
    unsigned int count = 0, index;
    (void)node;
    for (index = 0; index < OPTIONS; ++index)
        if (!(hidden & (1u << index))) ++count;
    return count;
}

void x70_menu_node_option_caption(const struct x70_menu_node *node, unsigned int key,
                                  int omit_icon, char *out, unsigned int capacity)
{
    const int index = option_index(key);
    const char *name;
    unsigned int length = 0;
    (void)node;
    if (!out || !capacity) return;
    out[0] = 0;
    if (index < 0) return;
    option_caption_omit_icon = omit_icon;
    name = option_names[index] + (omit_icon && (unsigned char)option_names[index][0] == 0xef ? 3 : 0);
    while (name[length] && length + 1 < capacity) ++length;
    memcpy(out, name, length);
    out[length] = 0;
}

/* The caption's own icon: NINE's text starts with one. */
unsigned int x70_menu_node_option_artwork(const struct x70_menu_node *node, unsigned int key)
{
    const int index = option_index(key);
    (void)node;
    return index >= 0 && (unsigned char)option_names[index][0] == 0xef ? 0xf115u : 0;
}

const struct x70_bitmap_resource *x70_bitmap_resource(unsigned int resource)
{
    return resource == 0x200000 ? (const struct x70_bitmap_resource *)(uintptr_t)resource : 0;
}

unsigned int FM_StockAction_stockArtwork(unsigned int resource)
{
    return resource == 0x200000 ? 0 : resource;
}

int ui_setting_availability(unsigned int setting, unsigned int key)
{
    const int index = option_index(key);
    (void)setting;
    return index >= 0 && ((disabled | disabled_for_button[stock_fn_operation]) & (1u << index)) ? 3 : 0;
}

unsigned int ui_setting_current_value(unsigned int setting)
{
    if (operations_read_count < 8) operations_read[operations_read_count++] = stock_fn_operation;
    return setting == FN_SETTING ? slot_current[stock_fn_operation] : 0;
}

void ui_apply_setting(unsigned int setting, unsigned int key)
{
    applied_setting = setting;
    applied_key = key;
    applied_operation = stock_fn_operation;
    if (setting == FN_SETTING) slot_current[stock_fn_operation] = key;
}

void ui_input_swap_state(int state)
{
    (void)state;
    ++swaps;
}

static void reset(void)
{
    unsigned int index;
    memcpy(slot_current, opening_slots, sizeof slot_current);
    stock_fn_operation = 0;
    assignment.children_18 = assignment_children;
    assignment.records_1c = assignment_records;
    for (index = 0; index < OPTIONS; ++index) {
        assignment_records[index].word[0] = option_keys[index] == 9u ? 0 : 0x100u + option_keys[index];
        assignment_records[index].word[1] = 0; /* plain caption has no icon */
    }
    hidden = disabled = 0;
    memset(disabled_for_button, 0, sizeof disabled_for_button);
    option_caption_omit_icon = 0;
    applied_setting = applied_key = applied_operation = 0;
    operations_read_count = 0;
    swaps = 0;
    for (index = 0; index < 8; ++index) {
        fn[index] = (struct x70_menu_row){
            .parent = (const struct x70_menu_node *)ui_qfn_fn_buttons_node,
            .child = &assignment, .key = index};
    }
    elsewhere = (struct x70_menu_row){.child = &assignment, .key = 0};
}

static uint32_t read_button(void *context, unsigned int index)
{
    (void)context;
    return stock_current(&fn[index]);
}

static void assign_button(void *context, unsigned int index, uint32_t key)
{
    (void)context;
    assert(stock_apply(&fn[index], key) == FM_Result_DONE);
}

UTEST(fn_assignment, shared_instance_isolation)
{
    reset();
    stock_fn_operation = 5;
    FM_TestStockButtonIsolation(&(struct FM_TestStockButtons){0, read_button, assign_button}, 9, 4);
    EXPECT_EQ(5u, stock_fn_operation);
}

UTEST(fn_assignment, icons_keep_mod_bitmaps_and_stock_glyphs)
{
    struct FM_ActionOption option;
    reset();
    assignment_records[0].word[0] = 0x200000;
    assignment_records[0].word[1] = 0x300; /* popup caption omits the icon */
    memset(&option, 0, sizeof option);
    ASSERT_TRUE(stock_option(&fn[0], 0, &option));
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0x200000u, option.artwork.value);
    assignment_records[0].word[0] = 0xf191;
    ASSERT_TRUE(stock_option(&fn[0], 0, &option));
    EXPECT_EQ(FM_IconKind_GLYPH, option.artwork.kind);
    EXPECT_EQ(0xf191u, option.artwork.value);
}

UTEST(fn_assignment, body_selects_the_button_rows)
{
    reset();
    EXPECT_EQ(FM_Setting_FnAssignment, FM_StockAction_setting(&fn[0]));
    EXPECT_EQ(FM_Setting_FnAssignment, FM_StockAction_setting(&fn[7]));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(&elsewhere));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(0));
}

UTEST(fn_assignment, current_reads_the_button_stock_selects)
{
    reset();
    stock_fn_operation = 5;
    EXPECT_EQ(9u, stock_current(&fn[2]));
    EXPECT_EQ(5u, stock_fn_operation);
    EXPECT_EQ(2u, operations_read[0]);
    EXPECT_EQ(6u, stock_current(&fn[5]));
    EXPECT_EQ(5u, stock_fn_operation);
    EXPECT_EQ(5u, operations_read[1]);
}

UTEST(fn_assignment, options_are_the_shared_function_list)
{
    struct FM_ActionOption option;
    reset();
    EXPECT_EQ(3, stock_count(&fn[1]));
    memset(&option, 0, sizeof option);
    ASSERT_TRUE(stock_option(&fn[1], 1, &option));
    EXPECT_EQ(6u, option.key);
    EXPECT_TRUE(option.allowed);
    EXPECT_STREQ("SIX", option.caption.utf8);
    EXPECT_EQ(1, option_caption_omit_icon);
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0x106u, option.artwork.value);
    EXPECT_FALSE(stock_option(&fn[1], -1, &option));
    EXPECT_FALSE(stock_option(&fn[1], 3, &option));
    hidden = 1u << 1;
    disabled = 1u << 2;
    EXPECT_EQ(2, stock_count(&fn[1]));
    ASSERT_TRUE(stock_option(&fn[1], 1, &option));
    EXPECT_EQ(9u, option.key);
    EXPECT_FALSE(option.allowed);
    /* The record names no icon: the caption's goes to the icon column and
     * leaves the name. */
    EXPECT_STREQ("NINE", option.caption.utf8);
    EXPECT_EQ(1, option_caption_omit_icon);
    EXPECT_EQ(FM_IconKind_GLYPH, option.artwork.kind);
    EXPECT_EQ(0xf115u, option.artwork.value);
}

UTEST(fn_assignment, apply_commits_the_button_stock_selects)
{
    reset();
    stock_fn_operation = 3;
    ASSERT_EQ(FM_Result_DONE, stock_apply(&fn[5], 9));
    EXPECT_EQ(FN_SETTING, applied_setting);
    EXPECT_EQ(9u, applied_key);
    EXPECT_EQ(5u, applied_operation);
    EXPECT_EQ(3u, stock_fn_operation);
    EXPECT_EQ(1, swaps);
    hidden = 1u << 2;
    applied_key = 0;
    ASSERT_EQ(FM_Result_REJECTED, stock_apply(&fn[5], 9));
    EXPECT_EQ(0u, applied_key);
    disabled = 1u << 0;
    ASSERT_EQ(FM_Result_REJECTED, stock_apply(&fn[5], 4));
    EXPECT_EQ(0u, applied_key);
    EXPECT_EQ(1, swaps);
}

UTEST(fn_assignment, availability_uses_and_restores_requested_button)
{
    struct FM_ActionOption option;
    reset();
    stock_fn_operation = 3;
    disabled_for_button[5] = 1u << 2;
    ASSERT_TRUE(stock_option(&fn[5], 2, &option));
    EXPECT_FALSE(option.allowed);
    EXPECT_EQ(3u, stock_fn_operation);
    ASSERT_TRUE(stock_option(&fn[3], 2, &option));
    EXPECT_TRUE(option.allowed);
    EXPECT_EQ(3u, stock_fn_operation);
    EXPECT_EQ(FM_Result_REJECTED, stock_apply(&fn[5], 9));
    EXPECT_EQ(3u, stock_fn_operation);
    EXPECT_EQ(0u, applied_key);
    EXPECT_EQ(0, swaps);
    EXPECT_EQ(FM_Result_DONE, stock_apply(&fn[3], 9));
    EXPECT_EQ(3u, applied_operation);
    EXPECT_EQ(3u, stock_fn_operation);
    EXPECT_FALSE(FM_StockSettingsExr2_fnAllows(FN_SETTING, 256, 9));
    EXPECT_FALSE(FM_StockSettingsExr2_fnApply(FN_SETTING, 256, 9));
    EXPECT_EQ(FM_STOCK_SETTINGS_EXR2_NO_KEY, FM_StockSettingsExr2_fnCurrent(FN_SETTING, 256));
    EXPECT_EQ(3u, stock_fn_operation);
}

UTEST_MAIN()
