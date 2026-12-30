/* The X70 1.10 body's IMAGE QUALITY rocker, with stock's setting, record and
 * input routines replaced by recorders. */
#include "stock_row_fixture.h"
#include "fm_stock_action_facts.h"
#include "provider.h"
#include "fm_stock_settings_exr2.h"
#include "../live_port.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "utest.h"
#include <string.h>

const unsigned int ui_qfn_fn_buttons_node[8] = {0};
struct x70_menu_node *menu_tree_roots[2];

static struct x70_menu_node quality_node, other_node;
static struct x70_menu_row quality = {.child = &quality_node, .kind = X70_MENU_ROW_CHOICE};
static struct x70_menu_row quality_native = {.child = &quality_node, .kind = X70_MENU_ROW_NATIVE};
static struct x70_menu_row other = {.child = &other_node, .kind = X70_MENU_ROW_CHOICE};

static int quality_value;
static int pending;
static unsigned int applied_setting;
static uint32_t applied_key;
static int applications, swaps, swap_state;
static int preview_applications, committed_applications;
static int zoom_saved, focus_published, zoom_reset, zoom_reset_save;
unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return 1; }
unsigned char interface_core_index(void) { return 0; }
const char *FM_StockSettingsExr2_qualityName(uint32_t key)
{
    static const char *const names[] = {"fine", "normal", "fine_raw", "normal_raw", "raw"};
    return key < 5 ? names[key] : 0;
}
static struct FM_SettingRef quality_ref(void)
{ return (struct FM_SettingRef){.setting = FM_SETTING(ImageQuality), .instance = FM_SETTING_LIVE}; }
static void stock_shows(unsigned int setting, uint32_t key)
{ FM_StockSettingsPresenterShows(FM_StockSettingsBody(), quality_ref(),
    setting == FM_STOCK_SETTING_QUALITY ? key : FM_ACTION_NONE); }
static void stock_list(bool open)
{ FM_StockSettingsPresenterList(FM_StockSettingsBody(), quality_ref(), open); }
static bool stock_resumed(void)
{ return FM_StockSettingsPresenterResumed(FM_StockSettingsBody(), quality_ref()); }

unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{
    return node == &quality_node ? FM_STOCK_SETTING_QUALITY : 0;
}

int ui_setting_get_current_profile_value_forward(int setting, int index)
{
    (void)index;
    return setting == FM_STOCK_SETTING_QUALITY ? quality_value : 0;
}
unsigned int ui_setting_current_value(unsigned int setting)
{ return setting == FM_STOCK_SETTING_QUALITY ? (unsigned int)quality_value : 0; }

int ui_setting_availability(unsigned int setting, unsigned int key)
{ (void)setting; (void)key; return 0; }
int ui_record_parameter_has_pending_change(int parameter)
{
    (void)parameter;
    return pending;
}

void ui_apply_setting(unsigned int setting, unsigned int key)
{
    if (FM_StockSettingsExr2_qualityIsPreview(setting)) ++preview_applications;
    else ++committed_applications;
    applied_setting = setting;
    applied_key = (uint32_t)key;
    ++applications;
    if (setting == FM_STOCK_SETTING_QUALITY) quality_value = (int)key;
}

void ui_input_swap_state(int state) { swap_state = state; ++swaps; }
void ui_save_electronic_zoom_setting2c6_and_snapshot888(void) { ++zoom_saved; }
void ui_apply_record_focus_preferences(void) { ++focus_published; }
void ui_reset_and_save_electronic_zoom_position(int save) { ++zoom_reset; zoom_reset_save = save; }

static void reset(void)
{
    pending = 0;
    applied_setting = 0;
    applied_key = FM_ACTION_NONE;
    applications = swaps = swap_state = 0;
    preview_applications = committed_applications = 0;
    zoom_saved = focus_published = zoom_reset = zoom_reset_save = 0;
}

/* The body keeps the open preview; drop whatever a previous case left. */
static void begin(void)
{
    (void)stock_preview(&quality, FM_ACTION_NONE);
    stock_shows(0, FM_ACTION_NONE);
    stock_list(0);
    reset();
}

UTEST(quality_preview, body_selects_the_quality_rows)
{
    EXPECT_EQ(FM_Setting_ImageQuality, FM_StockAction_setting(&quality));
    /* A screen stock draws itself keeps its own action. */
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(&quality_native));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(&other));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(0));
}

UTEST(quality_preview, each_step_applies_and_publishes_the_record)
{
    begin();
    quality_value = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 1));
    EXPECT_EQ(FM_STOCK_SETTING_QUALITY, applied_setting);
    EXPECT_EQ(1u, applied_key);
    EXPECT_EQ(1, applications);
    EXPECT_EQ(1, swaps);
    EXPECT_EQ(0, swap_state);
    EXPECT_EQ(1, zoom_saved);
    EXPECT_EQ(1, focus_published);
    EXPECT_EQ(0, zoom_reset);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 3));
    EXPECT_EQ(3u, applied_key);
    EXPECT_EQ(2, applications);
    EXPECT_EQ(2, zoom_saved);
    EXPECT_EQ(2, focus_published);
}

UTEST(quality_preview, previewing_the_rows_own_key_changes_nothing)
{
    begin();
    quality_value = 2;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 2));
    EXPECT_EQ(0, applications);
    EXPECT_EQ(0, zoom_saved);
    EXPECT_EQ(0, focus_published);
    /* The row showed the key, so no preview opened to end. */
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(0, applications);
    EXPECT_EQ(0, zoom_reset);
}

UTEST(quality_preview, ending_the_preview_restores_the_entry_key)
{
    begin();
    quality_value = 1;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 4));
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(FM_STOCK_SETTING_QUALITY, applied_setting);
    EXPECT_EQ(1u, applied_key);
    EXPECT_EQ(1, applications);
    EXPECT_EQ(1, swaps);
    EXPECT_EQ(1, zoom_reset);
    EXPECT_EQ(1, zoom_reset_save);
    EXPECT_EQ(1, zoom_saved);
    EXPECT_EQ(1, focus_published);
}

UTEST(quality_preview, apply_commits_and_the_next_preview_opens_again)
{
    begin();
    quality_value = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 2));
    ASSERT_EQ(FM_Result_DONE, stock_apply(&quality, 2));
    EXPECT_EQ(1, preview_applications);
    EXPECT_EQ(1, committed_applications);
    EXPECT_EQ(2u, applied_key);
    EXPECT_EQ(2, applications);
    /* The service owns the commit's record effects. */
    EXPECT_EQ(2, zoom_saved);
    EXPECT_EQ(2, focus_published);
    reset();
    quality_value = 2;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 4));
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(2u, applied_key);
}

UTEST(quality_preview, extended_quality_can_be_previewed_and_canceled)
{
    begin();
    quality_value = 0;
    /* jpeg-max uses key 6; key 5 is stock's aggregate availability query. */
    const struct FM_SettingChoice extra = {
        .key = 6, .saved_name = "ultra_fine",
        .value = {FM_SETTING_NAME, {.name = "ultra_fine"}}, .added = true,
        .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "fine"},
    };
    ASSERT_EQ(FM_SETTING_REASON_NONE, FM_StockSettingsEnroll(FM_StockSettingsBody(), quality_ref(), 1, &extra));
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 6));
    EXPECT_EQ(6u, applied_key);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(0u, applied_key);
    struct FM_SettingChoice raw = extra;
    raw.key = 7;
    raw.saved_name = raw.value.name = "ultra_fine_raw";
    raw.extension.stand_in = "fine_raw";
    ASSERT_EQ(FM_SETTING_REASON_NONE, FM_StockSettingsEnroll(FM_StockSettingsBody(), quality_ref(), 1, &raw));
    quality_value = 6;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 7));
    EXPECT_EQ(7u, applied_key);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(6u, applied_key);
    struct FM_SettingRead read;
    struct FM_SettingSelection selection;
    ASSERT_EQ(FM_SETTING_READ_OK, FM_StockSettingsRead(FM_StockSettingsBody(), quality_ref(), FM_SETTING_UI_READ, &read));
    ASSERT_TRUE(FM_StockSettingsFindName(FM_StockSettingsBody(), quality_ref(), read.revision, "ultra_fine", &selection));
    EXPECT_EQ(6u, selection.key);
    ASSERT_TRUE(FM_StockSettingsFindName(FM_StockSettingsBody(), quality_ref(), read.revision, "ultra_fine_raw", &selection));
    EXPECT_EQ(7u, selection.key);
    EXPECT_FALSE(FM_StockSettingsFindName(FM_StockSettingsBody(), quality_ref(), read.revision, "7", &selection));
    ASSERT_EQ(FM_Result_DONE, stock_apply(&quality, 7));
    EXPECT_EQ(7u, applied_key);
}

UTEST(quality_preview, a_pending_change_is_refused)
{
    begin();
    quality_value = 0;
    pending = 1;
    ASSERT_EQ(FM_Result_REJECTED, stock_preview(&quality, 1));
    ASSERT_EQ(FM_Result_REJECTED, stock_apply(&quality, 1));
    EXPECT_EQ(0, applications);
    EXPECT_EQ(0, zoom_saved);
    pending = 0;
    /* Nothing was previewed, so ending it writes nothing. */
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(0, applications);
    EXPECT_EQ(0, zoom_reset);
}

UTEST(quality_preview, a_pending_record_change_delays_restore)
{
    begin();
    quality_value = 1;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 3));

    pending = 1;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    FM_StockSettingsExr2_resumeRestore(&FM_StockAction_livePort);
    EXPECT_EQ(3, quality_value);
    EXPECT_EQ(0, zoom_reset);
    EXPECT_EQ(FM_Result_REJECTED, stock_preview(&quality, 4));

    pending = 0;
    FM_StockSettingsExr2_resumeRestore(&FM_StockAction_livePort);
    EXPECT_EQ(1, quality_value);
    EXPECT_EQ(1, zoom_reset);
    EXPECT_EQ(FM_Result_DONE, stock_preview(&quality, 4));
    EXPECT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
}

UTEST(quality_preview, stocks_own_list_resumes_the_preview_the_cover_ended)
{
    begin();
    quality_value = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 1));
    /* The cover leaves for stock's menu: its list ends the preview. */
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(0, quality_value);
    EXPECT_EQ(0, stock_resumed());
    reset();
    stock_shows(FM_STOCK_SETTING_QUALITY, 1);
    EXPECT_EQ(1, quality_value);
    EXPECT_EQ(1, applications);
    EXPECT_EQ(1, stock_resumed());
    stock_list(1);
    EXPECT_EQ(1, stock_resumed());
    /* The cover returns over stock's list and shows the same option: ending
     * its preview puts back the key the row first opened with. */
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 1));
    EXPECT_EQ(0, applications);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(0u, applied_key);
    EXPECT_EQ(0, quality_value);
    EXPECT_EQ(0, stock_resumed());
}

UTEST(quality_preview, leaving_stocks_list_ends_a_resumed_preview)
{
    begin();
    quality_value = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 3));
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    stock_shows(FM_STOCK_SETTING_QUALITY, 3);
    /* Stock's menu commits or puts back the key itself as its list goes. */
    stock_list(0);
    EXPECT_EQ(0, stock_resumed());
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(0, applications);
    /* The next preview opens at the key the row shows then. */
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 4));
    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    EXPECT_EQ(3u, applied_key);
}

UTEST(quality_preview, stocks_list_on_another_option_or_setting_resumes_nothing)
{
    begin();
    quality_value = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 1));
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    reset();
    stock_shows(FM_STOCK_SETTING_QUALITY, 2);
    EXPECT_EQ(0, applications);
    EXPECT_EQ(0, stock_resumed());
    /* The ended option is forgotten once stock's menu has shown its place. */
    stock_shows(FM_STOCK_SETTING_QUALITY, 1);
    EXPECT_EQ(0, applications);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, 1));
    ASSERT_EQ(FM_Result_DONE, stock_preview(&quality, FM_ACTION_NONE));
    reset();
    stock_shows(FM_STOCK_SETTING_QUALITY + 1, 1);
    EXPECT_EQ(0, applications);
    EXPECT_EQ(0, stock_resumed());
}

UTEST_MAIN()
