/* What the X70 1.10 body does when stock's menu commits a setting, with the
 * stock routines replaced by recorders. */
#include "fm_stock_action.h"
#include "fm_stock_action_facts.h"
#include "ui/record/ui_input_settings.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "utest.h"

struct x70_menu_node ui_setup_menu_node;
static struct x70_menu_node shooting, sound = {.parent_14 = &ui_setup_menu_node};
static struct x70_menu_node assist, world;
struct host_input_settings ui_input_settings = {.record_mode = 4};
unsigned int host_ui_mode = FM_STOCK_MODE_REC;

static int zoom_saved, focus_published, view_mode, swapped, refreshed, pending;

void ui_save_electronic_zoom_setting2c6_and_snapshot888(void) { ++zoom_saved; }
void ui_apply_record_focus_preferences(void) { ++focus_published; }
void ui_apply_available_view_mode(int record_mode) { view_mode = record_mode; }
void ui_input_swap_state(int state) { (void)state; ++swapped; }
static int applied;
static unsigned int applied_setting, applied_key;
void ui_apply_setting(unsigned int setting, unsigned int key)
{ ++applied; applied_setting = setting; applied_key = key; }
int ui_record_parameter_has_pending_change(int parameter) { (void)parameter; return pending; }
void ui_apply_record_mode_settings(int record_mode, int apply)
{ (void)apply; refreshed = record_mode; }
unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{
    return node == &assist ? FM_STOCK_SETTING_MF_ASSIST :
        node == &world ? FM_STOCK_SETTING_WORLDSELECT : 0;
}

UTEST(effects, what_else_a_commit_does)
{
    struct x70_menu_row row = {.parent = &shooting};

    /* IMAGE QUALITY publishes the record settings. */
    FM_StockAction_applied(&row, FM_STOCK_SETTING_QUALITY, 0);
    EXPECT_EQ(1, zoom_saved);
    EXPECT_EQ(1, focus_published);
    EXPECT_EQ(0, swapped);
    EXPECT_EQ(0, refreshed);

    /* IMAGE DISP. publishes the view mode and swaps the input snapshot. */
    FM_StockAction_applied(&row, FM_STOCK_SETTING_REC_VIEW, 0);
    EXPECT_EQ(4, view_mode);
    EXPECT_EQ(1, swapped);
    EXPECT_EQ(1, zoom_saved);

    /* Any other shooting setting has no further effect. */
    FM_StockAction_applied(&row, 0x99u, 0);
    EXPECT_EQ(0, refreshed);

    /* A SET-UP value refreshes the record snapshot, while recording and
     * with no change pending. */
    row.parent = &sound;
    pending = 1;
    FM_StockAction_applied(&row, 0x99u, 0);
    EXPECT_EQ(0, refreshed);
    pending = 0;
    host_ui_mode = FM_STOCK_MODE_REC + 1;
    FM_StockAction_applied(&row, 0x99u, 0);
    EXPECT_EQ(0, refreshed);
    host_ui_mode = FM_STOCK_MODE_REC;
    FM_StockAction_applied(&row, 0x99u, 0);
    EXPECT_EQ(4, refreshed);
}

UTEST(effects, rows_that_are_options_of_their_page)
{
    struct x70_menu_row row = {.parent = &assist, .key = 0};
    EXPECT_TRUE(FM_StockAction_commitsPageSetting(&row));
    row.key = 1;
    EXPECT_TRUE(FM_StockAction_commitsPageSetting(&row));
    row.key = 2;
    EXPECT_FALSE(FM_StockAction_commitsPageSetting(&row));
    row.parent = &world;
    row.key = 0;
    EXPECT_TRUE(FM_StockAction_commitsPageSetting(&row));
    row.key = 1;
    EXPECT_FALSE(FM_StockAction_commitsPageSetting(&row));
    row.parent = &shooting;
    row.key = 0;
    EXPECT_FALSE(FM_StockAction_commitsPageSetting(&row));
}

/* Color and strength do nothing while MF ASSIST is still STANDARD. */
UTEST(effects, a_focus_peak_highlight_choice_selects_peaking)
{
    struct x70_menu_row row = {.parent = &assist, .key = 2};
    applied = swapped = 0;
    EXPECT_TRUE(FM_StockAction_selectPageOption(&row));
    EXPECT_EQ(1, applied);
    EXPECT_EQ(FM_STOCK_SETTING_MF_ASSIST, applied_setting);
    EXPECT_EQ(2u, applied_key);
    /* Kept: a later BACK restores the inputs saved here. */
    EXPECT_EQ(1, swapped);
    /* A row of any other page is not an option of a setting. */
    row.parent = &shooting;
    EXPECT_FALSE(FM_StockAction_selectPageOption(&row));
    row.parent = &world;
    EXPECT_FALSE(FM_StockAction_selectPageOption(&row));
    EXPECT_EQ(1, applied);
}

UTEST_MAIN()
