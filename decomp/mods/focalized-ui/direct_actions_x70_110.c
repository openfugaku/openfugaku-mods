/* X70 1.10 direct stock calls (see direct_actions.h). */
#include "target_facts.generated.h"
#include "direct_actions.h"
#include "custom_wb.h"
#include "rows_x70_110.h"
#include "stock_screen_facts.h"
#include "api.h"
#include "host_settings.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_live.h"
#include "session.h"
#include "session_platform.h"
#include "shooting_shortcuts.h"
#include "stock_screen.h"
#include "fm_log.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "ui/record/frame_policy.h"
#include "ui/record/ui_input_settings.h"
#include "x70_menu_types.h"
#include "ui/dispatch/record_transfer_controller.h"
#include "ui/dispatch/record_transition_state.h"
#include "ui/menus/menu_session.h"

/* Stock's words change on other tasks; every access reads or writes memory. */
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

extern struct shared_frame_policy frame_policy;

/* Stock's Q release (ui_u_route_record_gate182_state_word) cancels the press's
 * hold timer before it requests Q. A held press whose 0xa10 GL takes over
 * needs the same, or the timer keeps opening Q after the direct call. */
int ui_cancel_timer17(void);

enum {
    SLIDER_MAXIMUM = 10,
    Q_NODE = FOCALIZED_MENU_ROOT_QUICK_MENU, Q_FOCUS_LEFT_EVENT = 0x48,
};

/* The pending-change gate stock's own key handlers use (0x009050d0). */
static int parameter_change_pending(void)
{
    return ui_record_parameter_has_pending_change(0) != 0;
}

static int slider_setting(unsigned int setting)
{
    return setting == Focalized_lcdSettings_x70_110[FOCALIZED_LCD_BRIGHTNESS] ||
        setting == Focalized_lcdSettings_x70_110[FOCALIZED_LCD_COLOR];
}

int Focalized_directSliderStep(unsigned int setting, unsigned int level)
{
    if (!slider_setting(setting) || level > SLIDER_MAXIMUM || parameter_change_pending())
        return FOCALIZED_DIRECT_REFUSED;
    ui_frame_set_field_113c8((int)setting);
    ui_apply_selected_display_adjustment(level);
    return FOCALIZED_DIRECT_DONE;
}

/* Stock's OK saves the active image (ui_setting_flags_backup, from machine
 * 28's action 92) and its return to SCREEN SET-UP commits it into the backup. */
int Focalized_directSliderFinish(unsigned int setting, unsigned int level)
{
    if (Focalized_directSliderStep(setting, level) != FOCALIZED_DIRECT_DONE)
        return FOCALIZED_DIRECT_REFUSED;
    ui_setting_flags_backup();
    ui_input_swap_state(FOCALIZED_INPUT_COMMIT_SNAPSHOT);
    return FOCALIZED_DIRECT_DONE;
}

static int recording(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return state.mode == FOCALIZED_STOCK_MODE_RECORD;
}

#ifdef FOCALIZED_LIVE_BEEP_CALL
/* Focal already clicks once per input. Stock also clicks on completion of
 * each live change, including the two separate axis restores on BACK.
 * CUSTOM ends the preview and reapplies WB to enter measurement.
 * Match the record machine's active snapshot, not the next queued input. */
static int live_preview_sound(int notification)
{
    enum { OPERATION_CLICK = 9, LIVE_APPLY = 0x1e };
    const volatile unsigned int *active = (const volatile unsigned int *)
        ((const unsigned char *)&frame_policy + FOCALIZED_LIVE_SNAPSHOT_OFFSET);
    if (notification == OPERATION_CLICK && Focalized_sessionAppOpen() &&
        active[0] == LIVE_APPLY && active[3] == FM_STOCK_ACTION_LIVE_APPLY_ORIGIN &&
        (Focalized_customWbActive() ||
         FM_StockSettingsExr2_liveIsPreview(Focalized_whiteBalanceSettings_x70_110[FOCALIZED_WB_SETTING])) &&
        Focalized_isWhiteBalanceSetting_x70_110(active[1]))
        return 0;
    return ui_request_system_beep(notification);
}
FM_HOOK_CALL(ui_handle_menu_execution_event, ui_request_system_beep,
              FOCALIZED_LIVE_BEEP_CALL, live_preview_sound);
#endif

int Focalized_directLiveApply(unsigned int setting, unsigned int key)
{
    if (!recording() || parameter_change_pending()) return FOCALIZED_DIRECT_REFUSED;
    return FM_StockAction_liveRequest(setting, key) ?
        FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

int Focalized_directFnCycle(unsigned int setting, unsigned int key, unsigned int role)
{
    if (!recording() || parameter_change_pending()) return FOCALIZED_DIRECT_REFUSED;
    /* Stock closes its temporary cursor with a commit before queueing
     * the cycle, and passes the originating Fn role to the record task. */
    ui_input_swap_state(FOCALIZED_INPUT_COMMIT_SNAPSHOT);
    ui_request_execution_1e_with_value((int)setting, (int)key, (int)role);
    return ui_record_avout_dispatch_candidate() == FOCALIZED_EXECUTOR_ACCEPTED ?
        FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

int Focalized_directRedEyeDetectable(void)
{
    /* The check stock makes before its question and again on its OK: the
     * played file's face records and flash, and the playback context. */
    return ui_state_00e8_transition_3_01023a00_helper_1() != 0;
}

/* A playback execution: its stock setter, then the playback executor
 * (ui_machine_76_event_dispatch), as stock's dialog handlers run them. */
static int playback_execute(void (*request)(void))
{
    request();
    return ui_machine_76_event_dispatch() == FOCALIZED_PLAYBACK_EXECUTION_ACCEPTED ?
        FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

int Focalized_directConfirm(enum Focalized_DirectConfirmation operation)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    int playback = operation >= FOCALIZED_DIRECT_ERASE_ALL;
    /* FORMAT and RESET WIRELESS are SET-UP rows: stock runs them in SET-UP,
     * and stock's mode follows the menu's SET-UP root (session_x70_110.c). */
    int mode_ok = playback ? state.mode == FOCALIZED_STOCK_MODE_PLAYBACK :
        state.mode == FOCALIZED_STOCK_MODE_RECORD || state.mode == FOCALIZED_STOCK_MODE_SETUP_RECORD ||
        state.mode == FOCALIZED_STOCK_MODE_SETUP_PLAYBACK;
    if (!mode_ok || parameter_change_pending())
        return FOCALIZED_DIRECT_REFUSED;
    switch (operation) {
    case FOCALIZED_DIRECT_FORMAT:
        /* Enables formatting and submits the native storage service request
         * (ui_machine_29_39_callbacks.c). */
        ui_system_format_action();
        return FOCALIZED_DIRECT_DONE;
    case FOCALIZED_DIRECT_RESET_WIRELESS:
        /* Clears and saves the stock location/WLAN settings. */
        ui_clear_location_and_wifi_backup_settings();
        return FOCALIZED_DIRECT_DONE;
    case FOCALIZED_DIRECT_ERASE_ALL:
        /* ERASE ALL FRAMES' OK on stock's dialog (UI_EXE_PLAY_DELETE_ALL). */
        return playback_execute(ui_request_execution_11b);
    case FOCALIZED_DIRECT_PROTECT_ALL:
    case FOCALIZED_DIRECT_UNPROTECT_ALL:
        /* The file requests machine 15 submits for SET ALL (0x1a2) and RESET
         * ALL (0x1a1). Stock's PROTECT dialog reaches them through machine 87,
         * whose choice between the two is the row under stock's menu cursor;
         * the routines themselves need no menu, cursor or machine state, and
         * leave what stock's path leaves. */
        if (operation == FOCALIZED_DIRECT_PROTECT_ALL) ui_playback_protect_cancel_30();
        else ui_playback_protect_cancel_32();
        return FOCALIZED_DIRECT_DONE;
    case FOCALIZED_DIRECT_RED_EYE:
        /* REMOVAL OK?'s OK (ui_state_00e8_transition_3_01023a00): its
         * selection gate and detection check, then UI_EXE_PLAY_RED_EYE
         * through the playback executor, which analyzes the frame and returns
         * to the playback display. The routine's last step, controller 0xe8's
         * state 3, is left to stock: only the active sub-controller (UI_SUB
         * 0xe8, which stock's own row OK selects) leaves that state again. */
        if (ui_selection_request_is_blocked(0) || !Focalized_directRedEyeDetectable())
            return FOCALIZED_DIRECT_REFUSED;
        return playback_execute(ui_request_execution_200);
    }
    return FOCALIZED_DIRECT_REFUSED;
}

int Focalized_directQMove(enum Focalized_DirectMove direction)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (state.screen != FOCALIZED_STOCK_Q || direction > FOCALIZED_DIRECT_DOWN)
        return FOCALIZED_DIRECT_REFUSED;
    ui_dispatch_menu_cursor_and_save_event(Q_FOCUS_LEFT_EVENT + (int)direction, Q_NODE, 1, 0);
    return FOCALIZED_DIRECT_DONE;
}

static int stock_in_q(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return state.screen == FOCALIZED_STOCK_Q;
}

/* Stock's Q key release on the shooting display requests execution 0x1f with
 * Q's node and runs the REC executor (ui_u_route_record_gate182_state_word,
 * 0x00fbe654, after its gates and the hold timer's cancel); the 0x83a message
 * then puts the shooting-menu controller in state 0x16 on Q's node. A press
 * held past stock's 1.5 s timer instead posts its hold event, whose handler
 * opens stock's Q editor; GL calls this in the event's place. */
int Focalized_directQOpen(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (state.screen != FOCALIZED_STOCK_SHOOTING ||
        ui_record_parameter_has_pending_change(0x56) ||
        ui_key_is_function_assigned(FOCALIZED_INPUT_KEY_Q))
        return FOCALIZED_DIRECT_REFUSED;
    ui_cancel_timer17();
    WRITE(*(volatile int *)((char *)&frame_policy + FOCALIZED_Q_EDIT_OFFSET), 0);
    ui_request_execution1f_kind1_value(Q_NODE);
    unsigned int result = (unsigned int)ui_record_control_dispatch_candidate();
    return result == FOCALIZED_EXECUTOR_ACCEPTED || result == FOCALIZED_EXECUTOR_COMPLETED ?
        FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

/* Stock's dial keys run these handlers in Q (machine 71, events 0x22/0x23);
 * each gates, requests record mode (8 or 9, 1) and runs the REC executor. */
int Focalized_directQAdjust(int direction)
{
    if (!stock_in_q() || !direction) return FOCALIZED_DIRECT_REFUSED;
    int result = direction > 0 ? ui_record_request_8_1_00fe16e4() : ui_record_request_9_1_00fe1804();
    return result ? FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

/* A short Q press runs the first on the press: it arms stock's long press
 * (controller state 0x17), or declines when EDIT/SAVE QUICK MENU is
 * unavailable or functions are locked. The second, on the release, closes Q
 * either way (record mode request (2, 0x1f)); only its pending-change gate
 * refuses. */
int Focalized_directQClose(void)
{
    if (!stock_in_q()) return FOCALIZED_DIRECT_REFUSED;
    (void)ui_state_008e_transition_17_00fdfeac();
    return ui_record_request_2_1f_00fdfa14() ? FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
static unsigned int interval_start_dispatch;
extern void ui_request_record_selector(int request, int kind);
extern void ui_set_execution(int id, int first, int second, int third, int fourth);

static void interval_record_selector(int request, int kind)
{
    if (READ(interval_start_dispatch)) {
        /* Stock's selector fills this argument from the cursor report.
         * Interval START came from the FocalUI Shooting menu. */
        ui_set_execution(0x1f, request, FOCALIZED_MENU_ROOT_SHOOTING, kind, 0);
        return;
    }
    ui_request_record_selector(request, kind);
}
FM_HOOK_CALL(ui_record_request_2_1f_00fdfc30, ui_request_record_selector, 1, interval_record_selector);
#else
extern struct x70_menu_node ui_shooting_menu_node;
#endif

int Focalized_directIntervalStart(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (state.mode != FOCALIZED_STOCK_MODE_RECORD || (state.screen != FOCALIZED_STOCK_SHOOTING &&
        state.screen != FOCALIZED_STOCK_MENU && state.screen != FOCALIZED_STOCK_MENU_PAGE))
        return FOCALIZED_DIRECT_REFUSED;
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    WRITE(interval_start_dispatch, 1);
#else
    /* START passes on the menu the cursor is in: the shooting menu, unless
     * stock's own menu is open. */
    FM_StockAction_forgetClosedMenu();
    if (!READ(menu_cursor.node_0)) menu_cursor_set_node((struct tree_node *)&ui_shooting_menu_node);
#endif
    unsigned int result = (unsigned int)ui_record_request_2_1f_00fdfc30();
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    WRITE(interval_start_dispatch, 0);
#endif
    return result == FOCALIZED_EXECUTOR_ACCEPTED || result == FOCALIZED_EXECUTOR_COMPLETED ?
        FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

/* Stock's playback operation gate: the same word the menu driver's readiness
 * reads (frame_policy.cat_bits[2]); stock drops keys while it is set. */
static int playback_busy(void)
{
    return *(const volatile unsigned long long *)((const char *)&frame_policy + FOCALIZED_PLAYBACK_BUSY_OFFSET) != 0;
}

static int playback(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return state.mode == FOCALIZED_STOCK_MODE_PLAYBACK;
}

#ifdef FOCALIZED_SETP_PLAY_DISPMODE
extern void ui_request_execution_12d(void);

enum { DISPLAY_ASPECT_ROW = 0xc3, ASPECT_UNCHANGED = 2 };
static unsigned int playback_aspect_before = ASPECT_UNCHANGED;

int Focalized_directPlaybackAspect(unsigned int key)
{
    const unsigned int setting = FOCALIZED_SETP_PLAY_DISPMODE;
    if (key > 1 || !playback() || playback_busy() ||
        ui_setting_availability(FOCALIZED_SETP_MENUCOM_ITEM, DISPLAY_ASPECT_ROW) ||
        ui_setting_availability(setting, key))
        return FOCALIZED_DIRECT_REFUSED;
    unsigned int previous = ui_setting_current_value(setting);
    if (previous == key) return FOCALIZED_DIRECT_DONE;

    ui_apply_setting(setting, key);
    if (ui_setting_current_value(setting) != key) return FOCALIZED_DIRECT_REFUSED;
    if (playback_aspect_before == ASPECT_UNCHANGED) playback_aspect_before = previous;
    return FOCALIZED_DIRECT_DONE;
}

void Focalized_directPlaybackAspectRefresh(void)
{
    unsigned int previous = playback_aspect_before;
    playback_aspect_before = ASPECT_UNCHANGED;
    if (previous == ASPECT_UNCHANGED || !playback() ||
        ui_setting_availability(FOCALIZED_SETP_MENUCOM_ITEM, DISPLAY_ASPECT_ROW) ||
        ui_setting_current_value(FOCALIZED_SETP_PLAY_DISPMODE) == previous)
        return;

    /* Like stock, redraw the photo only after leaving the menu with a
     * changed ratio. The redraw can replace the active display scene. */
    ui_submit_record_event(0x509);
    ui_request_execution_12d();
    (void)ui_machine_76_event_dispatch();
}
#endif

/* LEFT's and RIGHT's executions; their setters take an unused argument. */
static void previous_frame(void) { ui_request_execution_1c7(0); }
static void next_frame(void) { ui_request_execution_1cd(0); }

int Focalized_directFramesRead(struct Focalized_PlaybackFrames *out)
{
    if (!playback()) return 0;
    /* ui_u_mode_state: the frame count and the shown frame's index, both
     * derived by stock's playback; menu_session's field_00a4 is the shown
     * frame's protection. */
    out->count = (unsigned int)READ(ui_u_mode_state.value);
    out->index = READ(ui_u_mode_state.field_0054);
    out->protected_frame = READ(menu_session.value->field_00a4) == 1;
    out->busy = (unsigned char)playback_busy();
    return 1;
}

int Focalized_DirectFrame(enum Focalized_DirectFrame operation)
{
    struct Focalized_PlaybackFrames frames;
    if (!Focalized_directFramesRead(&frames) || frames.busy || !frames.count || parameter_change_pending())
        return FOCALIZED_DIRECT_REFUSED;
    switch (operation) {
    case FOCALIZED_DIRECT_FRAME_PREVIOUS:
        return playback_execute(previous_frame);
    case FOCALIZED_DIRECT_FRAME_NEXT:
        return playback_execute(next_frame);
    case FOCALIZED_DIRECT_FRAME_ERASE:
        if (frames.protected_frame) return FOCALIZED_DIRECT_REFUSED;
        return playback_execute(ui_request_execution_127);
    case FOCALIZED_DIRECT_FRAME_PROTECT:
        return playback_execute(ui_request_execution_1a6);
    }
    return FOCALIZED_DIRECT_REFUSED;
}

int Focalized_DirectFrame_progress(void)
{
    struct Focalized_PlaybackFrames frames;
    if (!Focalized_directFramesRead(&frames) || !frames.busy)
        return FOCALIZED_DIRECT_REFUSED;
    return ui_machine_76_event_dispatch() == FOCALIZED_PLAYBACK_EXECUTION_ACCEPTED ?
        FOCALIZED_DIRECT_PENDING : FOCALIZED_DIRECT_REFUSED;
}

int Focalized_directRecordSettingsRefresh(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    /* Stock's category return rebuilds the record snapshot through
     * ui_refresh_record_settings_for_changed_mode (0x009118bc), which calls
     * ui_apply_record_mode_settings (0x009112e4); the rail handler takes the
     * same pending gate at 0x00fd957c. */
    if (state.mode != FOCALIZED_STOCK_MODE_RECORD ||
        ui_record_parameter_has_pending_change(0x56))
        return FOCALIZED_DIRECT_REFUSED;
    ui_apply_record_mode_settings(READ(ui_input_settings.record_mode), 1);
    return FOCALIZED_DIRECT_DONE;
}

#ifdef FOCALIZED_RAIL_DIRECTION_OFFSET
/* The ordinary finder-close route opens SET-UP after committing the mode
 * and stopping the finder. Its caller treats 1 as a handled request and
 * completes SET-UP even with no native root to paint. Only consume the open
 * scheduled by Focalized's own mode request. */
static X70_SHARED volatile unsigned int focal_setup_open;
static int finish_setup_menu_open(int action, int option, int direction, int argument)
{
    if (action == 1 && option == 0 && direction == 0 && argument == 0 &&
        Focalized_stockInSetupMode() &&
        !Focalized_stockMenuOpen() &&
        __sync_bool_compare_and_swap(&focal_setup_open, 1, 0))
        return 1;
    return ui_dispatch_menu_cursor_and_save_event(action, option, direction, argument);
}
extern int finder_close_route_avout(void);
FM_HOOK_CALL(finder_close_route_avout, ui_dispatch_menu_cursor_and_save_event, 1, finish_setup_menu_open);

int Focalized_directRootMode(enum Focalized_DirectRoot root, int menu_destination)
{
    enum { OPERATION_SETUP = 3, OPERATION_RETURN = 4, MENU_SETUP = 7, MENU_SHOOTING = 5, MENU_PLAYBACK = 6 };
    struct Focalized_StockState state;
    unsigned int *direction = (unsigned int *)((unsigned char *)&frame_policy + FOCALIZED_RAIL_DIRECTION_OFFSET);
    int menu;

    Focalized_stockClassify(&state);
    /* Stock's active tab rail has depth 1 and classifies as MENU_OPENING. */
    menu = state.screen == FOCALIZED_STOCK_MENU || state.screen == FOCALIZED_STOCK_MENU_PAGE ||
        (state.screen == FOCALIZED_STOCK_MENU_OPENING && state.depth == 1);
    if (state.screen == FOCALIZED_STOCK_MODE_CHANGING)
        return FOCALIZED_DIRECT_REFUSED;
    if (root == FOCALIZED_DIRECT_ROOT_SETUP) {
        if (state.mode == FOCALIZED_STOCK_MODE_PLAYBACK) {
            if (state.screen != FOCALIZED_STOCK_PLAYBACK || playback_busy())
                return FOCALIZED_DIRECT_REFUSED;
        } else if (state.mode != FOCALIZED_STOCK_MODE_RECORD ||
            (!menu && state.screen != FOCALIZED_STOCK_SHOOTING) ||
            ui_record_parameter_has_pending_change(0x56) ||
            ui_category_code_bit_is_set(FOCALIZED_RAIL_SINGLE_SHOT_CATEGORY) ||
            ui_category_code_bit_is_set(FOCALIZED_RAIL_CONTINUOUS_SHOT_CATEGORY)) {
            return FOCALIZED_DIRECT_REFUSED;
        }
        WRITE(focal_setup_open, !menu_destination);
        if (!ui_select_next_operation_state(OPERATION_SETUP)) {
            WRITE(focal_setup_open, 0);
            return FOCALIZED_DIRECT_REFUSED;
        }
        ui_frame_set_field_d0b4(MENU_SETUP);
        WRITE(*direction, 1);
    } else {
        int return_to_playback = root == FOCALIZED_DIRECT_ROOT_PLAYBACK;
        enum Focalized_StockMode setup_mode = return_to_playback ?
            FOCALIZED_STOCK_MODE_SETUP_PLAYBACK : FOCALIZED_STOCK_MODE_SETUP_RECORD;
        if ((root != FOCALIZED_DIRECT_ROOT_SHOOTING && !return_to_playback) || state.mode != setup_mode ||
            (menu_destination ? !menu : !Focalized_stockSetupReady()) ||
            !ui_select_next_operation_state(OPERATION_RETURN))
            return FOCALIZED_DIRECT_REFUSED;
        WRITE(focal_setup_open, 0);
        /* The display route keeps the native cursor closed on the return. */
        ui_frame_set_field_d0b4(menu_destination ? (return_to_playback ? MENU_PLAYBACK : MENU_SHOOTING) : 0);
        WRITE(*direction, 0);
    }
    return FOCALIZED_DIRECT_DONE;
}
#endif

#ifdef FOCALIZED_CUSTOM_WB_SUBSTATE
extern int ui_frame_change_bits_17_18_1b_are_clear(void);
extern void ui_frame_set_field_1137c(int value);
extern void ui_frame_set_field_1138c(int value);
extern void ui_machine_28_action_66_helper_0_helper_3(void);
extern void ui_machine_26_action_8_helper_2(void);
extern void ui_reconcile_record_service_flags(void);
extern void ui_record_execute_2a_30(void);
extern void ui_record_execute_2b_32(void);

int Focalized_directCustomWbOpen(void)
{
    enum { CUSTOM_WB_EVENT = 301 };
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (state.screen != FOCALIZED_STOCK_SHOOTING || state.page != FOCALIZED_STOCK_PAGE_OTHER ||
        ui_record_parameter_has_pending_change(0x56) || !ui_frame_change_bits_17_18_1b_are_clear())
        return FOCALIZED_DIRECT_REFUSED;
    /* Stock's CWB branch enters this substate from its menu. The parent
     * controller dispatches the shutter to REC_CWB_START with the cursor off. */
    Focalized_stockCustomWbController(1);
    ui_frame_set_field_1137c(0);
    ui_machine_28_action_66_helper_0_helper_3();
    ui_frame_set_field_1138c(1);
    ui_machine_26_action_8_helper_2();
    ui_reconcile_record_service_flags();
    ui_submit_record_event(CUSTOM_WB_EVENT);
    return FOCALIZED_DIRECT_DONE;
}

int Focalized_directCustomWbAnswer(int accept)
{
    if (ui_record_parameter_has_pending_change(0x56))
        return FOCALIZED_DIRECT_REFUSED;
    if (accept) ui_record_execute_2a_30();
    else ui_record_execute_2b_32();
    /* The result's asynchronous completion can ask the REC menu
     * controller to close a cursor that was never opened. */
    Focalized_stockCustomWbController(0);
    return FOCALIZED_DIRECT_DONE;
}

int Focalized_directCustomWbClose(void)
{
    enum { RECORD_DISPLAY_EVENT = 258 };
    if (ui_record_parameter_has_pending_change(0x56))
        return FOCALIZED_DIRECT_REFUSED;
    Focalized_stockCustomWbController(0);
    ui_frame_set_field_1138c(0);
    ui_submit_record_event(RECORD_DISPLAY_EVENT);
    return FOCALIZED_DIRECT_DONE;
}
#endif

#ifdef FOCALIZED_RAW_CURSOR_ROLE
extern unsigned short overlay_current_event_reset_alias(void);
extern int playback_view_finish_control(void);
extern int ui_menu_get_current_setting_id(void);

static int raw_finish_setting(void)
{
    /* RAW Back uses the native close and returns to normal playback when
     * the current setting is the RAW root. Focalized owns that selection. */
    if (Focalized_sessionNativePlaybackHeld() && !Focalized_stockMenuOpen() &&
        overlay_current_event_reset_alias() == FOCALIZED_RAW_SETTINGS_SCENE) {
        return FOCALIZED_RAW_FIRST_SETTING - 1;
    }
    return ui_menu_get_current_setting_id();
}
FM_HOOK_CALL(playback_view_finish_control, ui_menu_get_current_setting_id, 1, raw_finish_setting);
#endif

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
extern void ui_menu_snapshot_current_report(int role);

static int replace_native_cursor(void)
{
    return Focalized_replacesStockMenu() && !FM_FocalHost_failed();
}

/* All native cursor opens enter through this wrapper. The other direct
 * caller of menu_cursor_dispatch_event passes only the ascend event 0x11.
 * While Focal owns the output, refuse opens that would move the native menu,
 * except for a row whose screen stock draws. */
int menu_cursor_dispatch_and_refresh(int action, int role, int key, int argument)
{
    enum { CURSOR_OPEN = 1, CURSOR_CLOSE = 2, CURSOR_ACCEPT = 0x1f,
           RECORD_LCD_DISPLAY = 0x0d, /* UI_MENU_KIND_REC_LCDDISP */
           PLAYBACK_ERASE = 0x3d };   /* UI_SETP_PLAY_ERASE_MENU's table */
    const int replace = replace_native_cursor();
    if (action == CURSOR_CLOSE && role == FOCALIZED_MENU_ROOT_SHOOTING && key == CURSOR_ACCEPT &&
        READ(interval_start_dispatch) && !Focalized_stockMenuOpen()) {
        /* Interval START needs the input commit and the successful close
         * result before the REC executor can arm its timer. */
        ui_input_swap_state(FOCALIZED_INPUT_COMMIT_SNAPSHOT);
        return 1;
    }
#ifdef FOCALIZED_RAW_CURSOR_ROLE
    if (Focalized_sessionNativePlaybackHeld() && !Focalized_stockMenuOpen()) {
        /* RAW's controller gets its selection from the Film Editor. */
        if (role == FOCALIZED_RAW_CURSOR_ROLE) return 1;
        /* Preview can carry a stale role because RAW opened without a cursor. */
        if (action == CURSOR_CLOSE &&
            overlay_current_event_reset_alias() == FOCALIZED_RAW_SETTINGS_SCENE) return 1;
    }
#endif
    const int record_cycle = (uintptr_t)__builtin_return_address(0) == FOCALIZED_FN_CYCLE_RETURN;
    /* DISP/BACK shares the immediate Fn selector. Stock opens its LCD display
     * table, picks the next setting, and closes it in one call without a menu. */
    const int display_cycle = record_cycle && role == RECORD_LCD_DISPLAY &&
        Focalized_SessionState() == FOCALIZED_SESSION_CLOSED && !Focalized_stockMenuOpen();
    /* The delete button in playback opens stock's ERASE choices. FocalUI
     * has no screen for it, so stock draws its own while FocalUI is closed. */
    const int playback_erase = role == PLAYBACK_ERASE &&
        Focalized_SessionState() == FOCALIZED_SESSION_CLOSED && !Focalized_stockMenuOpen();
    if (action == CURSOR_OPEN && replace && !display_cycle && !playback_erase &&
        !Focalized_sessionUsesStockMenu()) {
        if (record_cycle && Focalized_postRecordFnCycle(role)) return 0;
        FM_LOG_TEXT("FUI stock cursor open refused", (unsigned int)role);
        return 0;
    }
    /* Stock can create the first node with OPEN when it owns the display.
     * Other operations need the existing node before they can run. */
    if (action != CURSOR_OPEN && !Focalized_stockMenuNode()) return 0;
    int result = FM_StockSettingsExr2_dispatchMenu(action, role, key, argument);
    const struct x70_menu_node *node = Focalized_stockMenuNode();
    if (node) ui_menu_snapshot_current_report(node->index_0);
    return result;
}
FM_OVERRIDE(menu_cursor_dispatch_and_refresh);

extern int finder_validate_avout_request(void);

/* Fuji has already resolved the button assignment and checked the current
 * camera mode. Post the FocalUI picker so it opens after the native caller
 * has finished processing the refused cursor request. */
static int open_record_shortcut(int action, int role, int key, int argument)
{
    enum { CURSOR_OPEN = 1 };
    if (action == CURSOR_OPEN && replace_native_cursor() &&
        Focalized_postRecordShortcut(role)) return 0;
    return ui_dispatch_menu_cursor_and_save_event(action, role, key, argument);
}
FM_HOOK_CALL(finder_validate_avout_request, ui_dispatch_menu_cursor_and_save_event,
              1, open_record_shortcut);
#endif

#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
extern int ui_record_operation_is_available(int operation);

static int open_pc_save_setup(enum Focalized_StockMode mode, unsigned int method)
{
    enum { PLAYBACK_OPERATION = 2, PLAYBACK_MODE = 4 };
    if (!Focalized_stockSetupReady() || !ui_record_operation_is_available(PLAYBACK_OPERATION))
        return FOCALIZED_DIRECT_REFUSED;
    unsigned char *policy = (unsigned char *)&frame_policy;
    unsigned int *origin = (unsigned int *)(policy + FOCALIZED_PC_SAVE_ORIGIN_OFFSET);
    unsigned int *function = (unsigned int *)(policy + FOCALIZED_WLAN_FUNCTION_OFFSET);
    WRITE(*function, method);
    WRITE(*origin, mode == FOCALIZED_STOCK_MODE_SETUP_RECORD ? 1 : 2);
    return ui_select_next_operation_state(PLAYBACK_OPERATION) == PLAYBACK_MODE ?
        FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
}

static int open_pc_save_playback(const struct Focalized_StockState *state)
{
    enum { PC_SAVE = 9 };
    if (state->screen != FOCALIZED_STOCK_PLAYBACK || playback_busy() || parameter_change_pending())
        return FOCALIZED_DIRECT_REFUSED;
    const volatile unsigned int *function = (const volatile unsigned int *)
        ((const unsigned char *)&frame_policy + FOCALIZED_WLAN_FUNCTION_OFFSET);
    ((int (*)(void))FOCALIZED_PC_SAVE_PLAYBACK_ENTRY)();
    return *function == PC_SAVE ? FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_DECLINED;
}

extern int ui_machine_76_handle_transition144_states1_execution25b(void);

static int open_instax(const struct Focalized_StockState *state)
{
    enum { INSTAX_WLAN_FUNCTION = 11, PLAYBACK_INSTAX = 0x1d };
    if (state->screen != FOCALIZED_STOCK_PLAYBACK || playback_busy() || parameter_change_pending())
        return FOCALIZED_DIRECT_REFUSED;
    unsigned int *function = (unsigned int *)((unsigned char *)&frame_policy + FOCALIZED_WLAN_FUNCTION_OFFSET);
    const unsigned int previous = READ(*function);
    WRITE(*function, INSTAX_WLAN_FUNCTION);
    if (ui_machine_76_handle_transition144_states1_execution25b() != FOCALIZED_PLAYBACK_EXECUTION_ACCEPTED) {
        WRITE(*function, previous);
        return FOCALIZED_DIRECT_DECLINED;
    }
    WRITE(record_transition_state.field_006e, PLAYBACK_INSTAX);
    return FOCALIZED_DIRECT_DONE;
}
#endif

int Focalized_directOpen(enum Focalized_DirectOpening opening)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
    enum { PC_SAVE_EASY = 6, PC_SAVE_MANUAL_ROUTER = 7, PC_SAVE_MANUAL_SSID = 8 };
    switch (opening) {
    case FOCALIZED_DIRECT_OPENING_PC_SAVE_SETUP:
        return open_pc_save_setup(state.mode, PC_SAVE_EASY);
    case FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_ROUTER:
        return open_pc_save_setup(state.mode, PC_SAVE_MANUAL_ROUTER);
    case FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_SSID:
        return open_pc_save_setup(state.mode, PC_SAVE_MANUAL_SSID);
    case FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK:
        return open_pc_save_playback(&state);
    case FOCALIZED_DIRECT_OPENING_INSTAX:
        return open_instax(&state);
    default:
        break;
    }
#endif
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    if (opening == FOCALIZED_DIRECT_OPENING_WIRELESS) {
        /* Fuji remembers the source mode when both Wireless Communication
         * rows request operation 8. Wait for the source display's input. */
        if ((state.screen != FOCALIZED_STOCK_SHOOTING && state.screen != FOCALIZED_STOCK_PLAYBACK) ||
            parameter_change_pending() || (state.screen == FOCALIZED_STOCK_PLAYBACK && playback_busy()))
            return FOCALIZED_DIRECT_REFUSED;
        return ui_select_next_operation_state(8) == 7 ?
            FOCALIZED_DIRECT_DONE : FOCALIZED_DIRECT_REFUSED;
    }
#endif
    if (state.mode != FOCALIZED_STOCK_MODE_RECORD ||
        state.screen != FOCALIZED_STOCK_SHOOTING || parameter_change_pending())
        return FOCALIZED_DIRECT_REFUSED;
    if (opening != FOCALIZED_DIRECT_OPENING_FOCUS_AREA) return FOCALIZED_DIRECT_REFUSED;
    /* The Fn dispatcher's own first check, then its FOCUS AREA case. */
    if (ui_setting_get_current_profile_value_forward(Focalized_intervalStatusSettings_x70_110[0], 0) == 1)
        return FOCALIZED_DIRECT_REFUSED;
    int multi = ui_focus_mode_is_in_multi_mode_group();
    if (multi ? !ui_check_current_focus_area_setting_eligibility() :
        READ(ui_input_settings.focus_mode) != 0 || !ui_check_fixed_focus_area_setting_eligibility())
        return FOCALIZED_DIRECT_REFUSED;
    if (ui_key_is_function_assigned(FOCALIZED_FOCUS_AREA_FUNCTION_KEY)) {
        ui_start_record_direction_refresh_timer();
        ui_submit_record_event(FOCALIZED_DIRECTION_REFRESH_EVENT);
        ui_submit_record_event(FOCALIZED_DIRECTION_REFRESH_FOLLOW_EVENT);
        return FOCALIZED_DIRECT_DECLINED;
    }
    if (multi) ui_request_execution_89();
    else ui_request_execution_8e();
    (void)ui_record_control_dispatch_candidate();
    return FOCALIZED_DIRECT_DONE;
}
