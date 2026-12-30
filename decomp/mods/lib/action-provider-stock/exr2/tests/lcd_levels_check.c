/* The X70 1.10 body's LCD BRIGHTNESS and LCD COLOR ranges, with stock's
 * display routines replaced by recorders. */
#include "stock_row_fixture.h"
#include "provider.h"
#include "fm_stock_action_facts.h"
#include "fm_stock_settings_exr2.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "utest.h"
#include <string.h>

const unsigned int ui_qfn_fn_buttons_node[8] = {0};
struct x70_menu_node *menu_tree_roots[2];

static struct x70_menu_node brightness_node, color_node, other_node;
static struct x70_menu_row brightness = {.child = &brightness_node};
static struct x70_menu_row color = {.child = &color_node};
static struct x70_menu_row other = {.child = &other_node};

static unsigned int brightness_level = 5, color_level = 2;
static int pending;
static int frame_field;
static unsigned int adjusted_level;
static int adjustments, backups, swaps, swap_state;
static bool ui_task = true;
unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return ui_task ? 1 : 2; }
unsigned char interface_core_index(void) { return 0; }

unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{
    return node == &brightness_node ? FM_STOCK_SETTING_LCD_BRIGHTNESS :
        node == &color_node ? FM_STOCK_SETTING_LCD_CHROMA : 0;
}

int ui_setting_get_current_profile_value_forward(int setting, int index)
{
    (void)index;
    return setting == FM_STOCK_SETTING_LCD_BRIGHTNESS ? (int)brightness_level :
        setting == FM_STOCK_SETTING_LCD_CHROMA ? (int)color_level : 0;
}

int ui_setting_availability(unsigned int setting, unsigned int key)
{ (void)setting; (void)key; return 0; }
int ui_record_parameter_has_pending_change(int parameter)
{
    (void)parameter;
    return pending;
}

void ui_frame_set_field_113c8(int value) { frame_field = value; }
void ui_apply_selected_display_adjustment(unsigned int operation)
{ adjusted_level = operation; ++adjustments; }
void ui_setting_flags_backup(void) { ++backups; }
void ui_input_swap_state(int state) { swap_state = state; ++swaps; }

static void reset(void)
{
    pending = 0;
    frame_field = 0;
    adjusted_level = 0;
    adjustments = backups = swaps = swap_state = 0;
}

UTEST(lcd_levels, body_selects_the_lcd_settings)
{
    EXPECT_EQ(FM_Setting_LcdBrightness, FM_StockAction_setting(&brightness));
    EXPECT_EQ(FM_Setting_LcdColor, FM_StockAction_setting(&color));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(&other));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(0));
}

UTEST(lcd_levels, options_are_the_signed_offsets)
{
    struct FM_ActionOption option;
    EXPECT_EQ(11, stock_count(&brightness));
    memset(&option, 0, sizeof option);
    ASSERT_TRUE(stock_option(&brightness, 0, &option));
    EXPECT_EQ(0u, option.key);
    EXPECT_TRUE(option.allowed);
    EXPECT_STREQ("-5", option.caption.utf8);
    ASSERT_TRUE(stock_option(&brightness, 5, &option));
    EXPECT_EQ(5u, option.key);
    EXPECT_STREQ("0", option.caption.utf8);
    ASSERT_TRUE(stock_option(&brightness, 10, &option));
    EXPECT_EQ(10u, option.key);
    EXPECT_STREQ("+5", option.caption.utf8);
    EXPECT_FALSE(stock_option(&brightness, -1, &option));
    EXPECT_FALSE(stock_option(&brightness, 11, &option));
}

UTEST(lcd_levels, current_reads_the_rows_setting)
{
    brightness_level = 7;
    color_level = 3;
    EXPECT_EQ(7u, stock_current(&brightness));
    EXPECT_EQ(3u, stock_current(&color));
}

UTEST(lcd_levels, off_task_reads_are_refused)
{
    struct FM_ActionOption option;
    ui_task = false;
    EXPECT_EQ(0, stock_count(&brightness));
    EXPECT_EQ(FM_ACTION_NONE, stock_current(&brightness));
    EXPECT_FALSE(stock_option(&brightness, 0, &option));
    ui_task = true;
}

UTEST(lcd_levels, preview_steps_and_ends_at_the_start)
{
    reset();
    brightness_level = 4;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, 7));
    EXPECT_EQ(FM_STOCK_SETTING_LCD_BRIGHTNESS, frame_field);
    EXPECT_EQ(7u, adjusted_level);
    EXPECT_EQ(1, adjustments);
    EXPECT_EQ(0, backups);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, 9));
    EXPECT_EQ(9u, adjusted_level);
    EXPECT_EQ(2, adjustments);
    EXPECT_EQ(0, backups);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, FM_ACTION_NONE));
    EXPECT_EQ(4u, adjusted_level);
    EXPECT_EQ(3, adjustments);
    EXPECT_EQ(1, backups);
    EXPECT_EQ(1, swaps);
    EXPECT_EQ(0, swap_state);
}

UTEST(lcd_levels, apply_finishes_at_the_chosen_level)
{
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_apply(&color, 3));
    EXPECT_EQ(FM_STOCK_SETTING_LCD_CHROMA, frame_field);
    EXPECT_EQ(3u, adjusted_level);
    EXPECT_EQ(1, adjustments);
    EXPECT_EQ(1, backups);
    EXPECT_EQ(1, swaps);
    EXPECT_EQ(0, swap_state);
}

UTEST(lcd_levels, apply_drops_a_started_preview)
{
    reset();
    brightness_level = 6;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, 8));
    ASSERT_EQ(FM_Result_DONE, stock_apply(&brightness, 2));
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, FM_ACTION_NONE));
    EXPECT_EQ(0, adjustments);
    EXPECT_EQ(0, backups);
}

UTEST(lcd_levels, another_level_cannot_take_an_open_preview)
{
    reset();
    brightness_level = 6;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, 8));
    EXPECT_EQ(FM_Result_REJECTED, stock_preview(&color, 3));
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, FM_ACTION_NONE));
    EXPECT_EQ(6u, adjusted_level);
}

UTEST(lcd_levels, stock_refusals_are_rejected)
{
    reset();
    pending = 1;
    ASSERT_EQ(FM_Result_REJECTED, stock_preview(&brightness, 3));
    ASSERT_EQ(FM_Result_REJECTED, stock_apply(&brightness, 3));
    EXPECT_EQ(0, adjustments);
    EXPECT_EQ(0, backups);
    pending = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&brightness, FM_ACTION_NONE));
    EXPECT_EQ(0, adjustments);
    EXPECT_EQ(0, backups);
    ASSERT_EQ(FM_Result_REJECTED, stock_preview(&brightness, 11));
    ASSERT_EQ(FM_Result_REJECTED, stock_apply(&brightness, 11));
    EXPECT_EQ(0, adjustments);
}

UTEST_MAIN()
