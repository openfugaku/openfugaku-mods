/* The X70 1.10 body's FILM SIMULATION and WHITE BALANCE live preview, with
 * stock's picker transaction replaced by recorders. */
#include "fm_work.h"
#include "fm_critical_sections.h"
#include "ui/dispatch/record_transition_state.h"
#include "ui/record/ui_input_settings.h"
#include "stock_row_fixture.h"
#include "fm_stock_action_facts.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_live.h"
#include "stock_settings_cases.h"
#include "fujimod_actions.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "utest.h"
#include <string.h>

enum { COMMIT_KIND = 0x1fu, RESTORE_KIND = 0x1cu, APPLY_ORIGIN = 0xf000 };

const unsigned int ui_qfn_fn_buttons_node[8] = {0};

static const struct fujimod_action choice;
static struct x70_menu_node shooting_root = {.index_0 = 1};
static struct x70_menu_node film_node = {.parent_14 = &shooting_root};
static struct x70_menu_node wb_node = {.parent_14 = &shooting_root};
static struct x70_menu_node fn_node = {.index_0 = 0x88};
static struct x70_menu_node custom_fn_node = {.index_0 = 0x9a};
static struct x70_menu_node lcd_node;
static struct x70_menu_node other_parent;
static struct x70_menu_row film = {.parent = &shooting_root, .child = &film_node,
                                   .node = &film_node, .choice = &choice};
static struct x70_menu_row wb = {.parent = &shooting_root, .child = &wb_node,
                                 .node = &wb_node, .choice = &choice};
static struct x70_menu_row elsewhere = {.parent = &other_parent, .child = &film_node,
                                        .node = &film_node, .choice = &choice};
static struct x70_menu_row lcd = {.parent = &other_parent, .child = &lcd_node};
static struct x70_menu_row fn = {.child = &fn_node, .choice = &choice};
static struct x70_menu_row custom_fn = {.child = &custom_fn_node, .choice = &choice};
struct x70_menu_node *menu_tree_roots[2];
struct x70_menu_cursor menu_cursor;
/* The cursor stock would draw from when the request is made. */
static struct x70_menu_node *requested_from;
static unsigned int masked;
/* The settings dispatcher's preview state (lib/resources/settings.c): an apply
 * in a preview context begins one, and the picker's leave ends it. */
int FM_StockAction_livePreviewContext(unsigned int setting);
static int choice_previewed;
FM_CriticalToken FM_Critical_localEnter(void) { return masked++; }
void FM_Critical_localLeave(FM_CriticalToken token) { masked = token; }

static unsigned int host_current = 0x100;
static unsigned int custom_slot, saved_slot;
static int action_omits_current;
struct host_input_settings ui_input_settings;
unsigned int host_ui_mode = FM_STOCK_MODE_REC;
static int pending, dispatch_ok = 1;
static int last_request, last_value, last_option;
static unsigned int leave_event, leave_argument, leave_key;
static int leave_kind;
static unsigned int changed;
static char log_text[32];
static unsigned int logged;

void FM_MenuChanged_emit(void) { ++changed; }

#include "fm_event.h"
static const FM_Work *scheduled;
int FM_Work_schedule(const FM_Work *work) { scheduled = work; return 1; }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms)
{ (void)work; (void)ms; return 1; }
int ui_setting_get_current_profile_value_forward(int setting, int index)
{ (void)setting; (void)index; return (int)host_current; }

static void log_event(char event)
{
    if (logged + 1 < sizeof log_text) log_text[logged++] = event;
    log_text[logged] = 0;
}

unsigned int x70_menu_node_setting(const struct x70_menu_node *node)
{
    return node == &film_node ? FM_STOCK_SETTING_FILM_SIM :
        node == &wb_node ? FM_STOCK_SETTING_WB :
        node == &fn_node ? FM_STOCK_SETTING_QUALITY :
        node == &custom_fn_node ? 0x26u :
        node == &lcd_node ? FM_STOCK_SETTING_LCD_BRIGHTNESS : 0;
}

/* The presenter's keys are the values it stores (the camera body maps a
 * card film's row to its ID); the preview reads a value back as its key. */
int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{
    (void)node;
    return key == host_current ? 0 : -1;
}

int uicom_map_setting_code(unsigned int setting, int value, int to_code, int unused)
{
    (void)setting;
    (void)to_code;
    (void)unused;
    return value;
}

unsigned int action_current(const struct fujimod_action *action)
{
    (void)action;
    return action_omits_current ? FM_ACTION_NONE : host_current;
}

/* The setting's current value, which carries a mod's added choice that
 * the Q/Fn catalog omits. */
static unsigned int setting_current;
unsigned int ui_setting_current_value(unsigned int setting)
{
    (void)setting;
    return setting_current;
}

int ui_record_parameter_has_pending_change(int parameter)
{
    (void)parameter;
    return pending;
}

/* The record machine's state: at rest unless a check says otherwise. */
struct shared_record_transition_state record_transition_state;

void ui_request_execution_1e_with_value(int request, int value, int option)
{
    last_request = request;
    last_value = value;
    last_option = option;
    requested_from = menu_cursor.node_0;
    log_event('A');
}

int ui_record_avout_dispatch_candidate(void)
{
    log_event('D');
    return dispatch_ok;
}

int ui_apply_record_params_after_avout(void)
{
    log_event('P');
    return 0;
}

unsigned int ui_translate_setting_value(int phase, unsigned int menu, int setting)
{
    (void)phase;
    (void)menu;
    (void)setting;
    return custom_slot;
}

void ui_restore_menu_setting_context(int stage, unsigned int menu, int kind, int setting)
{
    (void)stage;
    (void)menu;
    (void)setting;
    if (kind == COMMIT_KIND) saved_slot = custom_slot;
    else custom_slot = saved_slot;
    log_event('M');
}

void ui_menu_update_input_state(unsigned int event, unsigned int argument, int kind,
                                unsigned int key)
{
    leave_event = event;
    leave_argument = argument;
    leave_kind = kind;
    leave_key = key;
    choice_previewed = 0;
    log_event(kind == COMMIT_KIND ? 'C' : kind == RESTORE_KIND ? 'R' : 'L');
}

/* Stock carries the request out: the setting holds it, then its event. */
static void carry_out(unsigned int setting, unsigned int key)
{
    if (FM_StockAction_livePreviewContext(setting)) choice_previewed = 1;
    host_current = key;
    FM_StockSettingsExr2_liveApplied(setting);
}

static void reset(void)
{
    choice_previewed = 0;
    FM_StockSettingsExr2_liveReset();
    memset(&menu_cursor, 0, sizeof menu_cursor);
    requested_from = 0;
    menu_tree_roots[1] = &shooting_root;
    scheduled = 0;
    action_omits_current = 0;
    setting_current = 0;
    custom_slot = saved_slot = 0;
    ui_input_settings.fsim = 0;
    record_transition_state.field_0038 = 0;
    pending = 0;
    dispatch_ok = 1;
    host_ui_mode = FM_STOCK_MODE_REC;
    last_request = last_value = last_option = 0;
    leave_event = leave_argument = leave_key = 0;
    leave_kind = 0;
    changed = 0;
    log_text[0] = 0;
    logged = 0;
}

static void reset_log_only(void)
{
    last_request = last_value = last_option = 0;
    log_text[0] = 0;
    logged = 0;
}

static uint32_t processing(void *context)
{
    (void)context;
    return host_current;
}

static void preview_step(void *context, uint32_t key)
{
    (void)context;
    assert(stock_preview(&film, key) == FM_Result_DONE);
    assert(stock_busy(&film));
}

static void witness(void *context)
{
    (void)context;
    host_current = (uint32_t)last_value;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    assert(!stock_busy(&film));
}

static void preview_cancel(void *context)
{
    (void)context;
    assert(stock_preview(&film, FM_ACTION_NONE) == FM_Result_DONE);
}

UTEST(live_preview, shared_preview_open_restore)
{
    reset();
    host_current = 0x100;
    FM_TestStockPreviewOpenRestore(&(struct FM_TestStockPreview){0, processing, preview_step,
        witness, preview_cancel}, 7);
}

/* Stock closed its menu in SET-UP and its cursor stays there. A request from
 * a menu would draw SET-UP over the shooting display, and Focal's close would
 * wait for a scene that never comes (-215). */
UTEST(live_preview, a_closed_menus_cursor_does_not_choose_the_screen)
{
    static struct x70_menu_node setup_root = {.index_0 = 0x49, .value_20 = 0xa2};
    for (unsigned int route = 0; route < 3; ++route) {
        reset();
        menu_cursor.node_0 = &setup_root;
        menu_cursor.value_4 = setup_root.value_20;
        if (route == 0) ASSERT_TRUE(FM_StockAction_liveChange(&film, 3, false));
        if (route == 1) ASSERT_TRUE(FM_StockAction_liveChange(&wb, 3, false));
        /* The white balance temperature and shift grid (direct_actions). */
        if (route == 2) ASSERT_TRUE(FM_StockAction_liveRequest(FM_STOCK_SETTING_WB, 3));
        EXPECT_EQ(APPLY_ORIGIN, last_option);
        EXPECT_TRUE(requested_from == 0);
        EXPECT_EQ(0, menu_cursor.value_4);
        EXPECT_EQ(0u, masked);
    }
}

/* An open menu is where stock draws: its cursor is left alone. */
UTEST(live_preview, an_open_menus_cursor_is_kept)
{
    reset();
    menu_cursor.node_0 = &shooting_root;
    menu_cursor.value_4 = 7;
    menu_cursor.active_1368 = 1;
    ASSERT_TRUE(FM_StockAction_liveChange(&film, 3, false));
    EXPECT_TRUE(requested_from == &shooting_root);
    EXPECT_EQ(7, menu_cursor.value_4);
    EXPECT_EQ(0u, masked);
}

/* Two previews in quick succession: the record machine carries the first
 * while the newest is asked for, and ends on the newest. */
UTEST(live_preview, two_previews_end_on_the_second)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    EXPECT_STREQ("CAD", log_text);
    pending = 1;
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 9));
    EXPECT_STREQ("", log_text);
    EXPECT_EQ(1, stock_busy(&film));
    pending = 0;
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_STREQ("AD", log_text);
    EXPECT_EQ(9, last_value);
    host_current = 9;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_EQ(0, stock_busy(&film));
    EXPECT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
}

UTEST(live_preview, a_shooting_only_film_finishes_the_queued_commit)
{
    reset();
    host_current = 7;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 20));
    EXPECT_EQ(20, last_value);
    pending = 1;
    ASSERT_EQ(FM_Result_DONE, stock_apply(&film, 20));
    ASSERT_TRUE(scheduled != 0);

    /* REC reports the applied film, while the Q action has no matching row. */
    host_current = 20;
    ui_input_settings.fsim = 20;
    action_omits_current = 1;
    pending = 0;
    reset_log_only();
    scheduled->run();
    EXPECT_STREQ("C", log_text);
    EXPECT_EQ(0, stock_busy(&film));
}

/* The record machine takes a request only at rest. While it carries one out
 * (and stock reports nothing pending), nothing is written over the request
 * it holds; the next one goes when it is at rest again. */
UTEST(live_preview, nothing_is_asked_while_the_record_machine_is_carrying_out)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    EXPECT_EQ(7, last_value);
    record_transition_state.field_0038 = 4;
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 9));
    EXPECT_STREQ("", log_text);
    EXPECT_EQ(0, last_value);
    record_transition_state.field_0038 = 0;
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_EQ(9, last_value);
}

/* A preview asked for while an apply waits wins: the camera ends on the
 * previewed option, not the committed one. */
UTEST(live_preview, a_preview_during_an_apply_wins)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    pending = 1;
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_apply(&film, 7));
    EXPECT_STREQ("", log_text);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 9));
    pending = 0;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_EQ(9, last_value);
    EXPECT_EQ(1, stock_busy(&film));
    host_current = 9;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_EQ(0, stock_busy(&film));
    EXPECT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
}

/* Ending a preview while its option is still in flight restores the choice
 * the picker opened with. */
UTEST(live_preview, ending_an_in_flight_preview_restores_the_committed)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    pending = 1;
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
    EXPECT_STREQ("", log_text);
    pending = 0;
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_STREQ("RAD", log_text);
    EXPECT_EQ(0x100, last_value);
    host_current = 0x100;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_EQ(0, stock_busy(&film));
}

/* BACK applies the opening choice after the restore leave. Taken as another
 * preview, it was one no leave ended: a film set later by a recipe was in use
 * but never saved, and lost at POWER off. */
UTEST(live_preview, back_leaves_no_setting_in_a_preview)
{
    struct x70_menu_row *const rows[] = {&film, &wb};
    const unsigned int settings[] = {FM_STOCK_SETTING_FILM_SIM, FM_STOCK_SETTING_WB};
    for (unsigned int i = 0; i < 2; ++i) {
        reset();
        host_current = 0x100;
        ASSERT_EQ(FM_Result_DONE, stock_preview(rows[i], 7));
        carry_out(settings[i], 7);
        EXPECT_EQ(1, choice_previewed);
        ASSERT_EQ(FM_Result_DONE, stock_preview(rows[i], FM_ACTION_NONE));
        EXPECT_EQ(0x100, last_value);
        carry_out(settings[i], 0x100);
        EXPECT_EQ(0, stock_busy(rows[i]));
        EXPECT_EQ(0, choice_previewed);
    }
}

/* The cursor is back on the opening choice when BACK is pressed, and stock
 * still carries that change: the preview is undone all the same. */
UTEST(live_preview, back_on_the_opening_choice_ends_the_preview)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    carry_out(FM_STOCK_SETTING_FILM_SIM, 7);
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 0x100));
    pending = 1;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
    carry_out(FM_STOCK_SETTING_FILM_SIM, 0x100);
    pending = 0;
    for (unsigned int i = 0; i < 3 && stock_busy(&film); ++i) {
        FM_StockSettingsExr2_liveResume();
        carry_out(FM_STOCK_SETTING_FILM_SIM, 0x100);
    }
    EXPECT_EQ(0, stock_busy(&film));
    EXPECT_EQ(0, choice_previewed);
}

/* The record machine still applies the previewed option: undone before that,
 * the option would land on the restored setting. */
UTEST(live_preview, back_waits_until_the_previewed_option_is_applied)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    record_transition_state.field_0038 = 4;
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
    EXPECT_STREQ("", log_text);
    EXPECT_EQ(1, stock_busy(&film));
    record_transition_state.field_0038 = 0;
    carry_out(FM_STOCK_SETTING_FILM_SIM, 7);
    EXPECT_STREQ("RAD", log_text);
    carry_out(FM_STOCK_SETTING_FILM_SIM, 0x100);
    EXPECT_EQ(0, stock_busy(&film));
    EXPECT_EQ(0, choice_previewed);
}

/* Another option asked for while BACK is carried out is a preview again, and
 * the next BACK undoes it. */
UTEST(live_preview, a_preview_during_the_restore_is_undone_by_the_next_back)
{
    struct x70_menu_row *const rows[] = {&film, &fn};
    const unsigned int settings[] = {FM_STOCK_SETTING_FILM_SIM, FM_STOCK_SETTING_QUALITY};
    for (unsigned int i = 0; i < 2; ++i) {
        reset();
        host_current = 0;
        ASSERT_TRUE(FM_StockAction_liveChange(rows[i], 1, false));
        carry_out(settings[i], 1);
        ASSERT_TRUE(FM_StockAction_liveChange(rows[i], FM_ACTION_NONE, false));
        ASSERT_TRUE(FM_StockAction_liveChange(rows[i], 2, false));
        carry_out(settings[i], 2);
        EXPECT_EQ(1, choice_previewed);
        reset_log_only();
        ASSERT_TRUE(FM_StockAction_liveChange(rows[i], FM_ACTION_NONE, false));
        EXPECT_EQ('R', log_text[0]);
        carry_out(settings[i], 0);
        EXPECT_EQ(0, choice_previewed);
        EXPECT_EQ(0, FM_StockAction_liveBusy(rows[i]));
    }
}

UTEST(live_preview, the_next_picker_waits_for_live_restoration)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);

    pending = 1;
    EXPECT_EQ(FM_Result_REJECTED, stock_preview(&wb, 6));
    EXPECT_EQ((int)FM_STOCK_SETTING_FILM_SIM, last_request);
    pending = 0;
    EXPECT_EQ(FM_Result_REJECTED, stock_preview(&wb, 6));
    FM_StockSettingsExr2_liveResume();
    EXPECT_EQ(RESTORE_KIND, leave_kind);
    EXPECT_EQ(0x100, last_value);
    host_current = 0x100;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);

    EXPECT_EQ(FM_Result_DONE, stock_preview(&wb, 6));
    EXPECT_EQ((int)FM_STOCK_SETTING_WB, last_request);
}

UTEST(live_preview, restore_reads_the_pickers_current_parent)
{
    struct x70_menu_node moved_parent = {.index_0 = 19};
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    film_node.parent_14 = &moved_parent;
    enum FM_Result result = stock_preview(&film, FM_ACTION_NONE);
    film_node.parent_14 = &shooting_root;
    EXPECT_EQ(FM_Result_DONE, result);
    EXPECT_EQ(RESTORE_KIND, leave_kind);
    EXPECT_EQ(19u, leave_argument);
}

UTEST(live_preview, body_selects_only_the_shooting_root_pickers)
{
    menu_tree_roots[1] = &shooting_root;
    EXPECT_EQ(FM_Setting_FilmSimulation, FM_StockAction_setting(&film));
    EXPECT_EQ(FM_Setting_WhiteBalance, FM_StockAction_setting(&wb));
    EXPECT_EQ(FM_Setting_None, FM_StockAction_setting(&elsewhere));
    EXPECT_EQ(FM_Setting_LcdBrightness, FM_StockAction_setting(&lcd));
}

UTEST(live_preview, only_a_temporary_film_choice_defers_still_tables)
{
    reset();
    host_current = 0x100;
    EXPECT_FALSE(FM_StockSettingsExr2_filmPreviewing());
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    EXPECT_TRUE(FM_StockSettingsExr2_filmPreviewing());
    host_current = 7;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_FILM_SIM);
    EXPECT_TRUE(FM_StockSettingsExr2_filmPreviewing());
    ASSERT_EQ(FM_Result_DONE, stock_apply(&film, 7));
    EXPECT_FALSE(FM_StockSettingsExr2_filmPreviewing());

    reset();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&wb, 6));
    EXPECT_FALSE(FM_StockSettingsExr2_filmPreviewing());
}

UTEST(live_preview, first_preview_commits_then_applies_and_ending_restores)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 7));
    EXPECT_STREQ("CAD", log_text);
    EXPECT_EQ(FM_STOCK_SETTING_FILM_SIM, last_request);
    EXPECT_EQ(7, last_value);
    EXPECT_EQ(APPLY_ORIGIN, last_option);
    EXPECT_EQ(0x11u, leave_event);
    EXPECT_EQ(1u, leave_argument);
    EXPECT_EQ(COMMIT_KIND, leave_kind);
    EXPECT_EQ(FM_STOCK_SETTING_FILM_SIM, leave_key);

    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 9));
    EXPECT_STREQ("AD", log_text);
    EXPECT_EQ(9, last_value);

    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
    EXPECT_STREQ("RAD", log_text);
    EXPECT_EQ(RESTORE_KIND, leave_kind);
    EXPECT_EQ(0x100, last_value);
}

UTEST(live_preview, apply_commits_and_skips_the_previewed_key)
{
    reset();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_apply(&wb, 4));
    EXPECT_STREQ("AD", log_text);
    host_current = 4;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_WB);
    EXPECT_STREQ("ADC", log_text);
    EXPECT_EQ(FM_STOCK_SETTING_WB, last_request);
    EXPECT_EQ(4, last_value);
    EXPECT_EQ(COMMIT_KIND, leave_kind);

    reset_log_only();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&wb, 6));
    host_current = 6;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_WB);
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_apply(&wb, 6));
    EXPECT_STREQ("C", log_text);
    EXPECT_EQ(COMMIT_KIND, leave_kind);

    reset_log_only();
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&wb, 6));
    host_current = 6;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_WB);
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_apply(&wb, 8));
    EXPECT_STREQ("AD", log_text);
    host_current = 8;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_WB);
    EXPECT_STREQ("ADC", log_text);
    EXPECT_EQ(8, last_value);
}

UTEST(live_preview, refusals_are_rejected)
{
    reset();
    pending = 1;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 3));
    EXPECT_EQ(1, stock_busy(&film));
    ASSERT_EQ(FM_Result_DONE, stock_apply(&film, 3));
    EXPECT_STREQ("", log_text);
    pending = 0;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
    EXPECT_STREQ("C", log_text);

    reset();
    dispatch_ok = 0;
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, 4));
    EXPECT_STREQ("CAD", log_text);
    EXPECT_EQ(1, stock_busy(&film));
    reset_log_only();
    ASSERT_EQ(FM_Result_DONE, stock_preview(&film, FM_ACTION_NONE));
    EXPECT_STREQ("RAD", log_text);
    EXPECT_EQ(0x100, last_value);

    reset();
    dispatch_ok = 0;
    host_current = 0x100;
    ASSERT_EQ(FM_Result_DONE, stock_apply(&film, 3));
    EXPECT_STREQ("AD", log_text);
    EXPECT_EQ(1, stock_busy(&film));
}

UTEST(live_preview, fn_back_publishes_the_restored_snapshot)
{
    reset();
    host_current = 0;
    ASSERT_TRUE(FM_StockAction_liveChange(&fn, 1, false));
    EXPECT_STREQ("CAD", log_text);
    EXPECT_EQ(2u, leave_event);
    EXPECT_EQ(0x88u, leave_argument);
    host_current = 1;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_QUALITY);

    reset_log_only();
    ASSERT_TRUE(FM_StockAction_liveChange(&fn, FM_ACTION_NONE, false));
    EXPECT_STREQ("RP", log_text);
    EXPECT_EQ(2u, leave_event);
    EXPECT_EQ(RESTORE_KIND, leave_kind);
}

UTEST(live_preview, back_ends_the_fn_transaction_when_the_opening_value_arrives)
{
    reset();
    host_current = 0;
    ASSERT_TRUE(FM_StockAction_liveChange(&fn, 1, false));
    host_current = 1;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_QUALITY);
    ASSERT_TRUE(FM_StockAction_liveChange(&fn, 0, false));

    pending = 1;
    reset_log_only();
    ASSERT_TRUE(FM_StockAction_liveChange(&fn, FM_ACTION_NONE, false));
    EXPECT_STREQ("", log_text);

    pending = 0;
    host_current = 0;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_QUALITY);
    EXPECT_STREQ("RP", log_text);
    ASSERT_TRUE(scheduled != 0);
    scheduled->run();
    EXPECT_STREQ("RP", log_text);
    EXPECT_EQ(0, FM_StockAction_liveBusy(&fn));
}

/* jpeg-max's ULTRAFINE keeps stock's FINE stored underneath and is not in
 * the Q/Fn catalog. The Fn picker commits it once the setting reads it,
 * instead of asking the record machine for it again on every apply. */
UTEST(live_preview, fn_commits_an_added_choice_the_stock_value_cannot_express)
{
    reset();
    host_current = 0;
    ASSERT_TRUE(FM_StockAction_liveChange(&fn, 6, true));
    EXPECT_STREQ("AD", log_text);
    EXPECT_EQ(6, last_value);
    EXPECT_EQ(1, FM_StockAction_liveBusy(&fn));

    reset_log_only();
    action_omits_current = 1;
    setting_current = 6;
    FM_StockSettingsExr2_liveApplied(FM_STOCK_SETTING_QUALITY);
    EXPECT_STREQ("C", log_text);
    EXPECT_EQ(COMMIT_KIND, leave_kind);
    EXPECT_EQ(6u, FM_StockAction_liveCurrent(&fn));
    EXPECT_EQ(0, FM_StockAction_liveBusy(&fn));
}

UTEST(live_preview, custom_fn_observes_the_live_slot_and_restores_its_context)
{
    reset();
    custom_slot = 2;
    ASSERT_TRUE(FM_StockAction_liveChange(&custom_fn, 4, false));
    EXPECT_STREQ("MCAD", log_text);
    EXPECT_EQ(2u, saved_slot);
    custom_slot = 4;
    FM_StockSettingsExr2_liveApplied(0x26);
    EXPECT_EQ(4u, FM_StockAction_liveCurrent(&custom_fn));
    EXPECT_EQ(0, FM_StockAction_liveBusy(&custom_fn));

    reset_log_only();
    ASSERT_TRUE(FM_StockAction_liveChange(&custom_fn, FM_ACTION_NONE, false));
    EXPECT_STREQ("MRP", log_text);
    EXPECT_EQ(2u, custom_slot);
}

/* Two previews in quick succession: the record machine carries the first
 * while the newest is asked for, and ends on the newest. */
UTEST_MAIN()
