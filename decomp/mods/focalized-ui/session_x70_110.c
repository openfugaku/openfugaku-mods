#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "fm_stock_menu_native.h"
#include "x70mod.h"
#include "fm_event.h"
#include "runtime_app.h"
/* X70 1.10 stock menu cursor, scenes and dispatcher integration. */
#include "session_stock_internal.h"
#include "session_stock_opening.h"
#include "session_internal.h"
#include "menu_tabs.h"
#include "focalized_log.h"
#include "fm_log.h"
#include "fujimod_actions.h"
#include "session.h"
#include "StockDisplay.h"
#include "stock_screen.h"
#include "stock_screen_facts.h"
#include "custom_wb.h"
#include "network_operation.h"
#include "MenuStack.h"
#include "../lib/text-entry/include/fm_text_entry.h"
#include "focus_area.h"
#include "direct_actions.h"
#include "q_menu.h"
#include "fm_focal_host_renderer.h"
#include "fm_focal_host_display.h"
#include "focal_ui.h"
#include "fm_focal_arena.h"
#include "target_facts.generated.h"
#include "focal_editor.h"
#include "menu_structure_x70_110.h"
#include "menu_writes_x70_110.h"
#include "fm_stock_settings.h"
#include "rows_x70_110.h"
#include "api.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_menu_driver.h"
#include "target_facts.generated.h"
#include "x70_stock_menu.h"
#include "ui/record/frame_policy.h"
#include "ui/record/ui_input_settings.h"
#include "x70_compositor.h"
#include "fm_osd_capture.h"
#include "fm_startup.h"
#include "x70_menu_setup.h"
#include "x70_screen_overlay.h"
#include "fm_task_stack.h"
#include "x70_lifetime.h"
#include "native_state_target.h"
#include "drivers/display/output_configuration_state.h"
#include "platform/osal/dispatch_channel_messages.h"
#include "ui/render/ov48b_state.h"
#include <string.h>

extern void FM_MenuDialog_setPresenter(int (*active)(void), void (*redraw)(void)) __attribute__((weak));

#define SCENE_STACK_BYTES 4096u
#define STOCK_TABLE_LIMIT 1000u
static struct FM_SettingRef quality_ref(void)
{ return (struct FM_SettingRef){.setting = FM_SETTING(ImageQuality), .instance = FM_SETTING_LIVE}; }

static X70_SHARED unsigned char *scene_stack;
/* The switch to stock (HANDING_OFF): a row's stock screen through stock's
 * menu, or a screen stock opens by request; and the recovery that positions
 * stock at the app's selection before closing. Tools read the phase as the run's
 * first word (firmware/x70/1.10/menu-parity.json, protocol.stock_flow). */
enum stock_flow {
    STOCK_IDLE,
    /* The driver moves stock's cursor to the row, across roots if needed. */
    STOCK_POSITIONING,
    /* The driver's key that opens the row (or, recovering, ascends to the
     * tab rail) is in flight. */
    STOCK_PRESSING,
    /* Stock left its page for the row's screen. */
    STOCK_SHOWN,
    /* The app stood on stock's shooting display: the driver's MENU opens
     * stock's menu, where the row's switch starts. */
    STOCK_MENU_OPENING,
    /* A screen stock opens by request (FOCUS AREA's grid): GL keeps its
     * last frame while stock's menu closes, makes the request from the
     * shooting display and closes once stock's screen replaces it. */
    STOCK_OPENING,
};

static struct stock_run {
    /* First word: the observer protocol reads only this phase. */
    enum stock_flow phase;
    const struct x70_menu_node *neutral, *parent;
    unsigned int neutral_row, identity, tab_rail;
    const struct Focalized_MenuItem *item;
    struct Focalized_MenuItem recovery;
    /* The neutral root's saved row, kept while stock's close would save its
     * own cursor row over it. */
    unsigned int saved_row_root, saved_row_key;
    unsigned char saved_row_held;
} Focalized_stockRun;

/* Stock's mode follows the root the app shows: SET-UP is what sleeps the sensor. */
enum root_follow {
    FOLLOW_IDLE,
    FOLLOW_MODE,    /* stock's operation controller switches modes */
    FOLLOW_STOPPED, /* stock refused; the session stays as it is */
};
static struct {
    enum root_follow phase;
    const struct x70_menu_node *root;
    FM_MenuId display_slider;
} stock_follow = { .display_slider = FM_MENU_NONE };
enum { FOLLOW_MODE_LIMIT_MS = 3000 };

/* SET-UP stops the sensor. While a display slider covers that menu,
 * let the same mode controller as the tab rail restore the picture.
 * FocalUI keeps the selection and the keys throughout. */
void Focalized_menuSliderShown(FM_MenuId row, int count, int step, int opened)
{
    (void)count;
    (void)step;
    if (!opened) return;
    stock_follow.display_slider = row;
    FM_FocalHost_schedule();
}

void Focalized_menuSliderClosed(FM_MenuId row)
{
    if (stock_follow.display_slider != row) return;
    stock_follow.display_slider = FM_MENU_NONE;
    FM_FocalHost_schedule();
}
static int following(void);

/* The phases of the session's one wait on stock (session_stock_opening.h):
 * stock's scenes and frames step the session in them (observe_scene,
 * stock_frame_drawn). A mode change, which has no such event, is looked at
 * each tick (follow_wait). */
static int stock_waiting(void)
{
    const enum stock_flow flow = READ(Focalized_stockRun.phase);
    return following() || flow == STOCK_OPENING || flow == STOCK_MENU_OPENING;
}

static void stock_go(enum stock_flow next)
{
    WRITE(Focalized_stockRun.phase, next);
}

static X70_SHARED unsigned int stock_keys[(FM_INPUT_KEY_NOTIFICATION_MIN + 31u) / 32u];
extern struct x70_menu_node ui_setup_menu_node, ui_shooting_menu_node;

/* A key stock took while it owns the display has been processed: the
 * switch may have returned. */
static void stock_input_completed(void)
{
    if (Focalized_SessionState() == FOCALIZED_SESSION_HANDING_OFF || Focalized_SessionState() == FOCALIZED_SESSION_CLOSING)
        FM_FocalHost_schedule();
}

static void native_menu_input_completed(void)
{
    if (Focalized_sessionAppOpen()) FM_FocalHost_schedule();
}

static void exposure_mode_check(void);
static int live_view_covered;
static int live_view_waits(const struct Focalized_StockState *state);

/* Stock treats codes from here up as its own status, battery, USB and timer
 * events, not a person's input (ui_policy_get_field_mode_0000_lt_600); no
 * control the menu shows changes with them. */
#define STOCK_STATUS_CODE_MIN 0x600u

static int observe_stock_input(unsigned int code, unsigned int operation,
                               unsigned int phase)
{
    /* This filter runs only after GL has declined the input. Observe native
     * controller changes after its handler, even when GL suppresses OSD draws. */
    (void)operation;
    if (code >= STOCK_STATUS_CODE_MIN) return 0;
    if (Focalized_sessionAppOpen() &&
        x70_menu_post(native_menu_input_completed)) FM_FocalHost_schedule();
    if (code < FM_INPUT_KEY_NOTIFICATION_MIN) {
        unsigned int bit = 1u << (code & 31u), index = code >> 5;
        if (phase == FM_INPUT_KEY_PRESS && Focalized_SessionState() == FOCALIZED_SESSION_HANDING_OFF)
            WRITE(stock_keys[index], READ(stock_keys[index]) | bit);
        else if (phase == FM_INPUT_KEY_RELEASE && (READ(stock_keys[index]) & bit)) {
            int result;
            WRITE(stock_keys[index], READ(stock_keys[index]) & ~bit);
            /* Stock can return ownership on the press. Its paired release
             * still completes a stock input after Focalized UI has resumed. The
             * UILIB queue also drains when the native menu queue has yielded. */
            result = x70_screen_overlay_post(stock_input_completed);
            if (result) result = x70_menu_post(stock_input_completed);
            if (result) stock_input_completed();
        }
    } else if (live_view_covered && x70_screen_overlay_post(exposure_mode_check) &&
               x70_menu_post(exposure_mode_check)) {
        exposure_mode_check();
    }
    return 0;
}

/* The rows the opened row's shared ancestors open from, as lib/menu-driver
 * reads them. */
static struct x70_menu_driver_opening handoff_openings[SESSION_MAX_DEPTH];

/* One step of lib/menu-driver opening the item's row: a handoff's, or an
 * explicit route's. */
static int driver_open(const struct Focalized_MenuItem *item, int (*open)(const struct x70_menu_driver_target *))
{
    if (item->native_parent_count > sizeof handoff_openings / sizeof handoff_openings[0]) return -1;
    for (unsigned int i = 0; i < item->native_parent_count; ++i)
        handoff_openings[i] = (struct x70_menu_driver_opening){item->native_parents[i].parent,
            item->native_parents[i].node, item->native_parents[i].key};
    return open(&(struct x70_menu_driver_target){
        item->stock_parent, item->stock_node, item->key, handoff_openings, item->native_parent_count});
}

#if !FOCALIZED_FOCAL_OWNED_CONTROLLERS
/* A row of a page of operations (RESIZE's sizes), which stock runs on its
 * own screen. A value's option (CUSTOM WHITE BALANCE) is not one: BACK on
 * its screen has to leave the value as it was. */
static int operation_row(const struct Focalized_MenuItem *item)
{
    struct x70_menu_row row;
    return x70_menu_node_raw_row(item->stock_parent, 0, &row) >= 0 && row.flags & X70_MENU_ROW_IN_ACTIONS;
}
#endif

static int select_handoff(void)
{
    int (*open)(const struct x70_menu_driver_target *) = x70_menu_driver_open;
    int status;
    if (!Focalized_stockRun.item || Focalized_stockRun.item->kind != FOCAL_ITEM_HANDOFF || Focalized_stockRun.item->disabled)
        return -1;
#if !FOCALIZED_FOCAL_OWNED_CONTROLLERS
    /* A recovery leaves stock on the row without activating it. */
    if (Focalized_stockRun.item != &Focalized_stockRun.recovery && operation_row(Focalized_stockRun.item))
        open = x70_menu_driver_open_activated;
#endif
    status = driver_open(Focalized_stockRun.item, open);
    if (status) return status;
    Focalized_stockRun.parent = Focalized_stockMenuNode();
    return 0;
}


/* Set by a request, cleared by the first stock commit after it: only that
 * commit is recorded (Focalized_Stock_Commit). */
static volatile unsigned int stock_commit_unlogged;

void Focalized_logStockRequest(enum Focalized_LogReason reason, const struct x70_menu_node *parent,
                             unsigned int key, const struct x70_menu_node *node)
{
    stock_commit_unlogged = 1;
    (void)FM_Log_write(Focalized_Stock_Request, FM_LOG_PTR(parent), key,
                        (unsigned int)reason | (unsigned int)Focalized_SessionState() << 8,
                        FM_LOG_PTR(node), 0);
}

/* VGLIB task, after each stock render. */
static void stock_frame_drawn(void)
{
    Focalized_stockFramePresented();
    if (Focalized_sessionMenuOnPanel() || stock_waiting()) FM_FocalHost_schedule();
}

int Focalized_sessionPlatformStockShown(void) { return x70_compositor_stock_shown(); }

static void observe_stock_commit(unsigned int engine, unsigned int processing)
{
    unsigned int output_engine;
    if (!Focalized_stockMenuOpen() || Focalized_stockMenuDepth() != 2) return;
    output_engine = display_engine1_configuration_word() == 1 ? 1u : 0u;
    if (engine == output_engine) {
        x70_compositor_note_stock_commit(engine);
        if (__sync_lock_test_and_set(&stock_commit_unlogged, 0))
            (void)FM_Log_write(Focalized_Stock_Commit, engine, processing, 0, 0, 0);
    }
}

static enum Focalized_StockStatus stock_root_step(void)
{
    const struct x70_menu_node *root = x70_menu_driver_switching_root();
    enum Focalized_StockStatus status = Focalized_sessionRootStep();
    if (status == FOCALIZED_STOCK_ROOT_READY) {
        Focalized_stockRun.neutral = root;
        Focalized_stockRun.neutral_row = Focalized_stockMenuRow();
        Focalized_stockRun.parent = Focalized_stockRun.neutral;
    }
    return status;
}

static int stock_active_in(enum Focalized_StockScreen screen);
static int following(void);
static int stock_left(enum Focalized_StockScreen screen);
static enum Focalized_StockStatus open_stock_menu(void);
static enum Focalized_StockStatus menu_opened_step(const struct Focalized_StockState *state);

static unsigned int logged_q_mismatch;
static void scene_on_stack(void *unused) { (void)unused; FM_FocalHost_schedule(); }
/* Focalized UI's overlays follow its feature; the menu session below
 * follows stock's scenes whenever FUJIMOD style replaces stock's menu, even
 * with the feature hidden. Registered without the feature so hiding it
 * releases a stock OSD capture it already holds. */
static volatile int boot_hold;
static void end_boot_hold(unsigned int reason)
{
    if (!__sync_lock_test_and_set(&boot_hold, 0)) return;
    FM_Startup_firstFrameShown();
    x70_compositor_release_stock_output();
    FM_LOG_TEXT("FUI boot hold ended", reason);
}

/* Stock's shooting display returns after a capture's blackout, and the layer
 * takes it over at its next frame step. Stock publishes its first frame there
 * either before or after the layer opens (X-E2S, 2026-12-18: before in one
 * shot of four, its REC icons then showed for one panel frame). This render
 * comes before that publication, so stock's OSD stays off from the blackout
 * until the layer's first frame (X-E2S emulator: this render comes about
 * 240 ms before stock enables its OSD window). Stock's own icons show at the
 * limit after they are due if the layer does not open. */
#define FOCALIZED_SHOOTING_RETURN_MS 500u
static int shooting_rendered;
static void layer_takes_shooting(int shooting)
{
    const int returned = shooting && !shooting_rendered;
    shooting_rendered = shooting;
    if (returned && Focalized_SessionState() == FOCALIZED_SESSION_CLOSED &&
        FM_FocalDisplay_owner() != FM_FOCAL_DISPLAY_STOCK && !FM_FocalHost_failed())
        x70_compositor_keep_stock_osd_off(FOCALIZED_SHOOTING_RETURN_MS);
}

static void observe_overlay_scene(void)
{
    struct Focalized_StockState state;
    int hidden = x70_screen_overlay_hidden(FM_FEATURE_KEY), shooting;
    Focalized_stockClassify(&state);
    shooting = state.screen == FOCALIZED_STOCK_SHOOTING && !hidden;
    /* Stock's own display is the shooting display's only overlay: it shows
     * at once. */
    if (boot_hold && state.screen == FOCALIZED_STOCK_SHOOTING && (hidden || FM_FocalHost_failed()))
        end_boot_hold(hidden ? 1u : 2u);
    /* The layer keeps the display through a shot. */
    shooting = !hidden && Focalized_stockShootingDisplay(&state);
    layer_takes_shooting(shooting);
    Focalized_overlayObserve(shooting);
}

static void observe_scene(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    unsigned int mismatch = Focalized_stockQMismatch();
    if (mismatch != logged_q_mismatch) {
        logged_q_mismatch = mismatch;
        if (mismatch) FM_LOG_TEXT("FUI Q unclassified", mismatch);
    }
    /* Read-only UILIB observation: session state changes only in the posted job.
     * This also observes modal screens whose cursor stays on the opener. */
    enum Focalized_SessionState phase = Focalized_SessionState();
    /* An app over a native controller (Q) follows its scenes. */
    int native = phase == FOCALIZED_SESSION_OPEN &&
        Focalized_sessionClose.stock == FOCALIZED_CLOSE_LEAVE_STOCK;
    if (phase == FOCALIZED_SESSION_CLOSED && FM_StockSettingsPresenterResumed(FM_StockSettingsBody(), quality_ref())) {
        const struct x70_menu_node *node = Focalized_stockMenuNode();
        if (!Focalized_stockMenuOpen() || !node ||
            x70_menu_node_setting(node) != Focalized_qualitySettings_x70_110[0])
            FM_FocalHost_schedule();
    }
    /* Stock's Q opens the Q app; the frame step opens it once stock is ready. */
    if (phase == FOCALIZED_SESSION_CLOSED && (state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q) &&
        !FM_FocalHost_failed() && Focalized_replacesStockMenu()) {
        Focalized_sessionPlatformWithholdStockOutput();
        FM_FocalHost_schedule();
    }
    /* Stock's menu opened by itself: the frame step replaces it once it has
     * settled, so each of its scenes asks for a step until then. */
    if (phase == FOCALIZED_SESSION_CLOSED && Focalized_replacesStockMenu() && !FM_FocalHost_failed() &&
        (state.screen == FOCALIZED_STOCK_MENU_OPENING || state.screen == FOCALIZED_STOCK_MENU))
        FM_FocalHost_schedule();
    if (phase == FOCALIZED_SESSION_CLOSED && live_view_waits(&state)) FM_FocalHost_schedule();
    if (phase == FOCALIZED_SESSION_OPENING || Focalized_openMenuPending() || stock_waiting())
        FM_FocalHost_schedule();
    if (phase == FOCALIZED_SESSION_OPEN && Focalized_networkOperationActive())
        FM_FocalHost_schedule();
    if (phase == FOCALIZED_SESSION_OPEN && (x70_menu_driver_switching_root() || stock_left(state.screen)))
        FM_FocalHost_schedule();
    if (native) {
        if (state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q) Focalized_sessionRedraw();
        else FM_FocalHost_schedule();
    }
    if (phase == FOCALIZED_SESSION_HANDING_OFF || phase == FOCALIZED_SESSION_RETURNING) {
        x70_compositor_hold_stock(state.screen == FOCALIZED_STOCK_Q || state.screen == FOCALIZED_STOCK_MENU);
        FM_Tasks_callOnStack(scene_stack + SCENE_STACK_BYTES, scene_on_stack, 0);
    }
}

int Focalized_sessionStockHandingOff(void) { return READ(Focalized_stockRun.phase) != STOCK_IDLE; }

int Focalized_sessionStockActivationPending(void)
{
    return READ(Focalized_stockRun.phase) == STOCK_PRESSING;
}

int Focalized_sessionStockReplaying(void)
{ return Focalized_openMenuPending() || x70_menu_driver_switching_root() != 0 || Focalized_stockRun.phase == STOCK_POSITIONING ||
    x70_menu_driver_busy(); }
static int stock_active_in(enum Focalized_StockScreen screen)
{
    return Focalized_StockScreen_isMenu(screen);
}

/* An explicit route is copied at the call site and advanced by the same UI
 * task and driver that own native menu handoffs. */
enum open_menu_phase {
    OPEN_MENU_IDLE, OPEN_MENU_COPYING, OPEN_MENU_START, OPEN_MENU_WAIT_MENU,
    OPEN_MENU_ROOT, OPEN_MENU_POSITION,
};
static X70_SHARED volatile unsigned int open_menu_phase;
X70_SHARED volatile int Focalized_openMenuStatus;
static const struct x70_menu_node *open_menu_root;
static unsigned short open_menu_keys[SESSION_MAX_DEPTH];
static unsigned int open_menu_depth;
/* The target row with the rows its ancestors open from. */
static struct Focalized_NativeParent open_menu_parents[SESSION_MAX_DEPTH];
static struct Focalized_MenuItem open_menu_selection;
/* The target's row in its parent's table. */
static unsigned int open_menu_raw;
static int tree_place(const struct x70_menu_node *node, int raw,
                      struct Focalized_AppOpening *place);

int Focalized_openMenu(const struct x70_menu_node *root,
                       const unsigned short *keys, unsigned int depth)
{
    unsigned int i;
    if ((root != &ui_shooting_menu_node && root != &ui_setup_menu_node) ||
        !keys || !depth || depth >= SESSION_MAX_DEPTH) return -22;
    if (!__sync_bool_compare_and_swap(&open_menu_phase, OPEN_MENU_IDLE, OPEN_MENU_COPYING)) return -16;
    open_menu_root = root;
    open_menu_depth = depth;
    for (i = 0; i < depth; ++i) open_menu_keys[i] = keys[i];
    WRITE(Focalized_openMenuStatus, 1);
    __sync_synchronize();
    WRITE(open_menu_phase, OPEN_MENU_START);
    FM_FocalHost_schedule();
    return 0;
}

int Focalized_openMenuPending(void)
{
    unsigned int phase = READ(open_menu_phase);
    return phase != OPEN_MENU_IDLE && phase != OPEN_MENU_COPYING;
}

static void open_menu_finish(int result)
{
    x70_menu_driver_reset();
    WRITE(Focalized_openMenuStatus, result);
    WRITE(open_menu_phase, OPEN_MENU_IDLE);
}

static int open_menu_resolve(void)
{
    const struct x70_menu_node *parent = open_menu_root;
    unsigned int level;
    for (level = 0; level < open_menu_depth; ++level) {
        const struct x70_menu_child *child = 0;
        unsigned int raw = 0;
        while (x70_menu_child_next(parent, &raw, &child, 0))
            if ((unsigned int)child->key == open_menu_keys[level]) break;
        if (!child || (unsigned int)child->key != open_menu_keys[level]) return -1;
        if (level + 1u == open_menu_depth) {
            open_menu_raw = raw - 1u;
            open_menu_selection = (struct Focalized_MenuItem){
                .stock_parent = parent, .stock_node = child->node,
                .key = (unsigned int)child->key, .native_parents = open_menu_parents,
                .native_parent_count = level};
        } else {
            if (!child->node) return -1;
            open_menu_parents[level] = (struct Focalized_NativeParent){
                parent, child->node, (unsigned int)child->key};
            parent = child->node;
        }
    }
    return 0;
}

/* The request as an event of the session's phase: 1 when CLOSED or OPEN
 * took it for this step. Any other phase (an opening, a handoff, a close)
 * settles first, and an app's teardown runs normally until stock has
 * regained its menu. */
int Focalized_openMenuEvent(enum Focalized_SessionState session)
{
    struct Focalized_StockState state;
    int result;
    unsigned int phase = READ(open_menu_phase);
    if (phase == OPEN_MENU_IDLE || phase == OPEN_MENU_COPYING) return 0;
    if (FM_FocalHost_failed() || FM_FocalHost_tearingDown()) {
        open_menu_finish(-1);
        return 0;
    }
    if (session != FOCALIZED_SESSION_OPEN && session != FOCALIZED_SESSION_CLOSED) return 0;
    Focalized_stockClassify(&state);
    int direct_screen = state.screen == FOCALIZED_STOCK_SHOOTING;
    if (Focalized_replacesStockMenu()) {
        if (state.screen == FOCALIZED_STOCK_MODE_CHANGING || following()) return 0;
        direct_screen |= Focalized_stockSetupReady() ||
            (state.screen == FOCALIZED_STOCK_PLAYBACK && open_menu_root == &ui_setup_menu_node);
        if (phase == OPEN_MENU_START && direct_screen) {
            struct Focalized_AppOpening place;
            if (open_menu_resolve()) { open_menu_finish(-22); return 1; }
            result = tree_place(open_menu_selection.stock_parent, (int)open_menu_raw, &place);
            if (!result) result = Focalized_sessionOpenAt(place, open_menu_root, &open_menu_selection);
            open_menu_finish(result ? -1 : 0);
            return 1;
        }
    }
    if (Focalized_fujimodStyle()) {
        open_menu_finish(-1);
        return 1;
    }
    /* Stock's own menu: the app hands it the display first. */
    if (session == FOCALIZED_SESSION_OPEN) {
        if (phase == OPEN_MENU_START && Focalized_sessionAppOpen())
            Focalized_sessionReleaseToStock();
        return 0;
    }
    switch (phase) {
    case OPEN_MENU_START:
        if (open_menu_resolve()) { open_menu_finish(-22); return 1; }
        if (Focalized_replacesStockMenu()) Focalized_sessionPlatformWithholdStockOutput();
        if (Focalized_StockScreen_isMenu(state.screen)) {
            WRITE(open_menu_phase, OPEN_MENU_ROOT);
            FM_FocalHost_schedule();
        } else if (state.screen == FOCALIZED_STOCK_SHOOTING) {
            result = x70_menu_driver_press(X70_MENU_DRIVER_CONFIRM, 0);
            if (result < 0) open_menu_finish(-1);
            else WRITE(open_menu_phase, OPEN_MENU_WAIT_MENU);
        } else open_menu_finish(-1);
        return 1;
    case OPEN_MENU_WAIT_MENU:
        result = x70_menu_driver_pressed();
        if (result < 0) open_menu_finish(-1);
        else if (!result && Focalized_StockScreen_isMenu(state.screen)) {
            WRITE(open_menu_phase, OPEN_MENU_ROOT);
            FM_FocalHost_schedule();
        }
        return 1;
    case OPEN_MENU_ROOT:
        if (!x70_menu_driver_switching_root()) {
            if (Focalized_stockMenuNode() == open_menu_root) {
                WRITE(open_menu_phase, OPEN_MENU_POSITION);
                FM_FocalHost_schedule();
                return 1;
            }
            if (x70_menu_driver_switch_root(open_menu_root)) { open_menu_finish(-1); return 1; }
        }
        result = x70_menu_driver_switch_step();
        if (result < 0) open_menu_finish(-1);
        else if (!result) {
            WRITE(open_menu_phase, OPEN_MENU_POSITION);
            FM_FocalHost_schedule();
        }
        return 1;
    case OPEN_MENU_POSITION:
        if (Focalized_replacesStockMenu()) {
            /* Leave stock at the top-level opening row. The app restores the
             * full route in its own model, including hosted mod pages. */
            const struct x70_menu_node *child = open_menu_depth > 1u ?
                open_menu_parents[0].node : open_menu_selection.stock_node;
            unsigned int key = open_menu_depth > 1u ?
                open_menu_parents[0].key : open_menu_selection.key;
            result = FM_menuDriverSelect(open_menu_root, key, child);
            if (result) { open_menu_finish(-1); return 1; }
            open_menu_finish(0);
            if (!Focalized_sessionRequestRoute(&open_menu_selection))
                WRITE(Focalized_openMenuStatus, -1);
        } else {
            result = driver_open(&open_menu_selection, x70_menu_driver_open);
            if (result < 0) open_menu_finish(-1);
            else if (!result) open_menu_finish(0);
        }
        return 1;
    default:
        open_menu_finish(-1);
        return 1;
    }
}

int Focalized_sessionStockActive(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return stock_active_in(state.screen);
}

static int stock_left(enum Focalized_StockScreen screen)
{
    /* Stock's mode change as it follows the app's root is not a leave. */
    if (stock_active_in(screen) || following()) return 0;
    if (stock_screen_session && Focalized_stockSetupReady()) return 0;
    return !stock_screen_session || (screen != FOCALIZED_STOCK_SHOOTING &&
        screen != FOCALIZED_STOCK_PLAYBACK && screen != FOCALIZED_STOCK_MODE_CHANGING);
}

int Focalized_sessionStockLeft(void)
{
    if (Focalized_sessionNativePlaybackHeld() || Focalized_customWbActive() ||
        Focalized_networkOperationActive() || Focalized_focusAreaActive()) return 0;
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    /* Q's setting previews can temporarily change the recording controller
     * while the camera stays in REC. Leave only for a different screen owner. */
    if (Focalized_qSessionActive() && state.mode == FOCALIZED_STOCK_MODE_RECORD &&
        state.screen != FOCALIZED_STOCK_CANVAS)
        return Focalized_stockMenuOpen();
    return stock_left(state.screen);
}

int Focalized_sessionStockOnOwnScreen(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (stock_screen_session && (following() || Focalized_stockSetupReady())) return 1;
    return state.screen == FOCALIZED_STOCK_SHOOTING || state.screen == FOCALIZED_STOCK_PLAYBACK;
}

int Focalized_sessionStockSettledOnOwnScreen(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    /* A screen stock opened by request (FOCUS AREA's grid, CUSTOM WB) has
     * replaced the shooting display: it is stock's own. */
    if (READ(Focalized_stockRun.phase) == STOCK_OPENING && !Focalized_stockOpeningPending() &&
        !stock_active_in(state.screen) && state.screen != FOCALIZED_STOCK_SHOOTING &&
        state.screen != FOCALIZED_STOCK_MODE_CHANGING) return 1;
    return state.page == FOCALIZED_STOCK_PAGE_OTHER &&
        (state.screen == FOCALIZED_STOCK_SHOOTING || state.screen == FOCALIZED_STOCK_PLAYBACK);
}

static int stock_claims_page(enum Focalized_StockScreen screen, enum Focalized_StockPage page);

/* The shooting and playback displays open their roots on MENU/OK; only the
 * menu's own scenes have its tab rail and lists. A live canvas keeps REC's
 * controller idle while owning MENU/OK. */
enum Focalized_InputFocus Focalized_sessionStockFocus(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (!stock_active_in(state.screen))
        return state.screen == FOCALIZED_STOCK_PLAYBACK ? FOCALIZED_INPUT_PLAYBACK :
            state.screen == FOCALIZED_STOCK_SHOOTING ? FOCALIZED_INPUT_SHOOTING :
            FOCALIZED_INPUT_STOCK_SCREEN;
    if (!stock_claims_page(state.screen, state.page))
        return FOCALIZED_INPUT_STOCK_SCREEN;
    return state.depth == 1 ? FOCALIZED_INPUT_TAB_RAIL : FOCALIZED_INPUT_MENU_CONTENT;
}

int Focalized_sessionStockClaims(unsigned int scene)
{
    if (Focalized_sessionNativePlaybackHeld()) return 1;
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    const enum Focalized_StockPage page = Focalized_StockPage_ofScene(scene);
    if (Focalized_customWbActive() && (page == FOCALIZED_STOCK_PAGE_CUSTOM_WB ||
        page == FOCALIZED_STOCK_PAGE_CUSTOM_WB_RESULT)) return 1;
    if (Focalized_focusAreaActive() && Focalized_focusAreaPage(page)) return 1;
    if (Focalized_networkOperationActive() &&
        page >= FOCALIZED_STOCK_PAGE_WIRELESS_CONNECT &&
        page < FOCALIZED_STOCK_PAGE_NETWORK_FOLLOWUP) return 1;
    return stock_claims_page(state.screen, page);
}

static int stock_claims_page(enum Focalized_StockScreen screen, enum Focalized_StockPage page)
{
    if (screen == FOCALIZED_STOCK_Q_OPENING || screen == FOCALIZED_STOCK_Q) return page == FOCALIZED_STOCK_PAGE_REC_Q_MENU;
    return page == FOCALIZED_STOCK_PAGE_REC_MENU || page == FOCALIZED_STOCK_PAGE_SETUP_MENU || page == FOCALIZED_STOCK_PAGE_PLAY_MENU;
}

const struct x70_menu_node *Focalized_sessionStockNode(void) { return Focalized_stockMenuNode(); }

/* The root MENU opens in the current mode, at the row stock saved for it. */
const struct x70_menu_node *Focalized_sessionStockOpeningRoot(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    switch (state.root) {
    case FOCALIZED_STOCK_ROOT_SETUP: return &ui_setup_menu_node;
    case FOCALIZED_STOCK_ROOT_PLAYBACK: return FOCALIZED_X70_PLAYBACK_ROOT;
    default: return &ui_shooting_menu_node;
    }
}

static int saved_row_valid(const struct x70_menu_node *root)
{
    return root->index_0 >= 0 && (unsigned int)root->index_0 <
        Focalized_stockMenuSavedRows();
}

/* Any context: what MENU would open, and stock's language. */
unsigned int Focalized_sessionStockStartKey(void)
{
    const struct x70_menu_node *root = Focalized_sessionStockOpeningRoot();
    unsigned int saved = saved_row_valid(root) ?
        Focalized_stockMenuSavedRow((unsigned int)root->index_0) : 0;
    return ((unsigned int)root ^ (saved + 1u) * 0x9e3779b1u) +
        FM_FocalHost_language() * 0x85ebca77u;
}

static int Focalized_stockTableEnd(const struct x70_menu_node *node, unsigned int raw)
{
    return Focalized_stockChildIsEnd_x70_110(&node->children_18[raw]) &&
        !node->children_18[raw].node;
}

int Focalized_stockTableHasKey(const struct x70_menu_node *node, uint32_t key)
{
    unsigned int raw;
    if (!node || !node->children_18) return 0;
    for (raw = 0; raw < STOCK_TABLE_LIMIT && !Focalized_stockTableEnd(node, raw); ++raw)
        if ((uint32_t)node->children_18[raw].key == key) return 1;
    return 0;
}

/* The value row whose action lists `table`'s options: the page and raw row
 * that own the option popup stock's cursor is in. */
static int Focalized_stockOptionValue(const struct x70_menu_node *table,
                                      const struct x70_menu_node **page,
                                      unsigned int *raw)
{
    const struct x70_menu_node *parent = table ? table->parent_14 : 0;
    unsigned int row, index;
    struct FM_MenuNode value;
    struct FM_Action action;
    struct FM_ActionOption option;
    if (!parent || !parent->children_18) return 0;
    for (row = 0; row < STOCK_TABLE_LIMIT && !Focalized_stockTableEnd(parent, row); ++row) {
        if (parent->children_18[row].node != table) continue;
        if (FM_Menu_getNode(FM_StockMenu_rowId(parent, row), &value) != FM_Result_DONE ||
            value.kind != FM_MenuKind_VALUE || value.action == FM_ACTION_NONE ||
            FM_Action_get(value.action, &action) != FM_Result_DONE ||
            action.count <= 0) continue;
        /* The action lists this table's options: every option it shows is a
         * row of the table. */
        for (index = 0; index < (unsigned int)action.count; ++index) {
            if (FM_Action_getOption(value.action, (int)index, &option) != FM_Result_DONE ||
                !Focalized_stockTableHasKey(table, (uint32_t)option.key)) break;
        }
        if (index < (unsigned int)action.count) continue;
        *page = parent;
        *raw = row;
        return 1;
    }
    return 0;
}

/* The place in the menu tree of row `raw` of stock's node `node` (no row
 * for a negative `raw`): the pages from its top-level menu down to it. A
 * node under none of the tree's top-level menus is the place's own root. */
static int tree_place(const struct x70_menu_node *node, int raw,
                      struct Focalized_AppOpening *place)
{
    const struct x70_menu_node *chain[FOCALIZED_OPENING_DEPTH + 1];
    const FM_MenuId root = FM_Menu_getRootId();
    unsigned int depth = 0, index, first = 1;
    memset(place, 0, sizeof *place);
    place->option = FM_ACTION_NONE;
    /* Up to the top-level menu the node is under. Stock's menus have nodes
     * above them that the tree does not list. */
    for (; node; node = node->parent_14) {
        if (depth == FOCALIZED_OPENING_DEPTH + 1)
            return FOCALIZED_SESSION_ERROR_SELECTED_ITEM_UNMAPPED;
        chain[depth++] = node;
        if (FM_Menu_getParentId(FM_StockMenu_id(node)) == root) {
            first = 0;
            break;
        }
    }
    if (!depth) return FOCALIZED_SESSION_ERROR_MENU_BUILD;
    /* Under none of them, stock opened the outermost page by itself (the Q
     * editor): the menu starts from that page. */
    place->root = first ? FM_StockMenu_id(chain[depth - 1]) : root;
    for (index = first; index < depth; ++index)
        place->path[place->depth++] = FM_StockMenu_id(chain[depth - 1 - index]);
    place->row = raw < 0 ? FM_MENU_NONE : FM_StockMenu_rowId(chain[0], (unsigned int)raw);
    if (place->root == root) Focalized_placeShootingLink(place);
    return place->root == FM_MENU_NONE ? FOCALIZED_SESSION_ERROR_MENU_BUILD : 0;
}

int Focalized_sessionStockPrimePlace(struct Focalized_AppOpening *place)
{
    const struct x70_menu_node *root = Focalized_sessionStockOpeningRoot();
    unsigned int selected, raw;
    if (!saved_row_valid(root)) return FOCALIZED_SESSION_ERROR_MENU_BUILD;
    /* Stock saves the row by its key. */
    selected = Focalized_stockMenuSavedRow((unsigned int)root->index_0);
    for (raw = 0; root->children_18 && !Focalized_stockChildIsEnd_x70_110(&root->children_18[raw]);
         ++raw)
        if ((unsigned int)root->children_18[raw].key == selected)
            return tree_place(root, (int)raw, place);
    return tree_place(root, -1, place);
}

/* Capture the native occurrence before the existing root restore ascends.
 * history[depth] is the raw cursor saved by menu_cursor_change_level. */
const struct Focalized_MenuItem *Focalized_sessionStockCaptureSelection(unsigned int *tab_rail)
{
    static struct Focalized_MenuItem selection;
    static struct Focalized_NativeParent parents[SESSION_MAX_DEPTH];
    const struct x70_menu_node *node = Focalized_stockMenuNode();
    unsigned int depth = Focalized_stockMenuDepth(), count, raw;
    *tab_rail = depth == 1;
    if (!node || !depth || depth >= SESSION_MAX_DEPTH) return 0;
    raw = Focalized_stockMenuRow();
    if (*tab_rail) {
        node = node->children_18[raw].node;
        if (!node) return 0;
        raw = 0;
        depth = 2;
    }
    selection = (struct Focalized_MenuItem){
        .declaration = Focalized_RowDeclaration_x70_110(node, node->children_18[raw].node,
            node->children_18[raw].key), .stock_parent = node,
        .stock_node = node->children_18[raw].node,
        .key = node->children_18[raw].key};
    count = depth - 2;
    selection.native_parents = parents;
    selection.native_parent_count = count;
    while (depth > 2) {
        const struct x70_menu_node *parent = node->parent_14;
        if (!parent) return 0;
        --depth;
        raw = READ(menu_cursor.history_12c0[depth].start);
        parents[depth - 2] = (struct Focalized_NativeParent){parent, node,
            parent->children_18[raw].key};
        node = parent;
    }
    Focalized_stockRun.neutral = node;
    Focalized_stockRun.neutral_row = raw;
    return &selection;
}

int Focalized_sessionStockOpenPlace(struct Focalized_AppOpening *place)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q) {
        /* Q reads its native controller directly: there is no menu place. */
        memset(place, 0, sizeof *place);
        place->root = place->row = FM_MENU_NONE;
        place->option = FM_ACTION_NONE;
        return 0;
    }
    return Focalized_sessionStockLocate(place);
}

/* The page stock's cursor returns to: the top-level menu, at the row that
 * opened the pages below it. */
static void Focalized_stockNeutral(const struct x70_menu_node *node, unsigned int depth,
                                   unsigned int raw)
{
    if (depth >= 3) raw = READ(menu_cursor.history_12c0[2].start);
    while (node && !Focalized_topLevelMenu(node) && node->parent_14) node = node->parent_14;
    Focalized_stockRun.neutral = node;
    Focalized_stockRun.neutral_row = raw;
}

/* Stock's menu is open: it is the neutral cursor handoffs start from and
 * return to. Its node and row, as a place in the menu tree. */
int Focalized_sessionStockLocate(struct Focalized_AppOpening *place)
{
    const struct x70_menu_node *node = Focalized_stockMenuNode();
    const struct x70_menu_node *page;
    struct x70_menu_row row;
    unsigned int raw = Focalized_stockMenuRow(), owner;
    int result;
    if (Focalized_stockMenuDepth() == 1) {
        /* The rail: stop stock on its chosen page and return there. */
        if (!node || !node->children_18 || raw >= STOCK_TABLE_LIMIT ||
            Focalized_stockTableEnd(node, raw) || !node->children_18[raw].node)
            return FOCALIZED_SESSION_ERROR_SELECTED_ITEM_UNMAPPED;
        page = node->children_18[raw].node;
        Focalized_stockNeutral(page, 2, 0);
        result = tree_place(page, -1, place);
        if (!result) place->tab_rail = 1;
        return result;
    }
    if (Focalized_stockOptionValue(node, &page, &owner)) {
        /* The popup: stop stock on the row that opens it, and open the menu
         * at that row with the popup's option. */
        if (raw >= STOCK_TABLE_LIMIT || Focalized_stockTableEnd(node, raw))
            return FOCALIZED_SESSION_ERROR_SELECTED_ITEM_UNMAPPED;
        Focalized_stockNeutral(page, Focalized_stockMenuDepth(), owner);
        result = tree_place(page, (int)owner, place);
        if (!result) place->option = (uint32_t)node->children_18[raw].key;
        return result;
    }
    Focalized_stockNeutral(node, Focalized_stockMenuDepth(), raw);
    /* Stock's cursor counts the rows it shows. */
    if (x70_menu_node_row(node, READ(menu_cursor.filtered_c), &row))
        return tree_place(node, -1, place);
    return tree_place(node, (int)row.raw, place);
}

void Focalized_sessionStockHandoff(const struct Focalized_MenuItem *item)
{
    const struct x70_menu_node *root = item ? item->stock_parent : 0;
    Focalized_logStockRequest(FOCALIZED_LOG_HANDOFF, root, item ? item->key : 0,
                            item ? item->stock_node : 0);
    stock_go(STOCK_IDLE);
    Focalized_stockRun.item = item;
    Focalized_stockRun.tab_rail = 0;
    if (stock_follow.phase == FOLLOW_MODE && stock_screen_session) return;
    if (stock_follow.phase == FOLLOW_MODE) {
        /* An intentionally open native menu follows its in-flight transition. */
        stock_follow.phase = FOLLOW_IDLE;
        stock_go(STOCK_MENU_OPENING);
        return;
    }
    stock_follow.root = 0;
    Focalized_sessionRootClear();
    root = Focalized_rootAbove(root);
    /* On stock's own screen the switch first opens stock's menu, which
     * starts at a root of its own (menu_opened_step). */
    if (root && root != Focalized_stockRun.neutral && !stock_screen_session) {
        /* A row under the other root: stock's category key moves its menu
         * there first, as part of the switch to stock. */
        (void)Focalized_sessionRootRequest(root);
    }
}

/* Recovery selects the GL row through native ancestor transitions, but never
 * sends the final activation key. A controller already in flight owns its exit. */
void Focalized_sessionStockRecoveryBegin(const struct Focalized_MenuItem *item, unsigned int tab_rail)
{
    struct Focalized_StockState state;
    int own_screen;
    Focalized_stockClassify(&state);
    own_screen = stock_screen_session && state.screen == FOCALIZED_STOCK_SHOOTING;
    int can_position = own_screen || Focalized_StockScreen_isMenu(state.screen);
    can_position |= stock_follow.phase == FOLLOW_MODE ||
        (stock_screen_session && Focalized_stockSetupReady());
    if (!item || !can_position || Focalized_sessionStockActivationPending() ||
        state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q) return;
    Focalized_stockRun.recovery = *item;
    Focalized_stockRun.recovery.kind = FOCAL_ITEM_HANDOFF;
    Focalized_sessionStockHandoff(&Focalized_stockRun.recovery);
    Focalized_stockRun.tab_rail = tab_rail;
    if (READ(Focalized_stockRun.phase) == STOCK_MENU_OPENING ||
        (stock_screen_session && !own_screen)) return;
    /* On stock's own screen stock's menu opens first, then positions. */
    if (own_screen) (void)open_stock_menu();
    else stock_go(STOCK_POSITIONING);
}

/* CLOSING: the recovery's positioning, then the tab rail's ASCEND. */
enum Focalized_StockStatus Focalized_sessionStockRecoveryStep(void)
{
    int result;
    if (Focalized_stockRun.phase == STOCK_IDLE && stock_screen_session &&
        Focalized_stockRun.item == &Focalized_stockRun.recovery &&
        Focalized_sessionStockOnOwnScreen()) return open_stock_menu();
    if (Focalized_stockRun.phase == STOCK_MENU_OPENING) {
        struct Focalized_StockState state;
        Focalized_stockClassify(&state);
        return menu_opened_step(&state);
    }
    if (Focalized_stockRun.phase == STOCK_PRESSING) {
        if (x70_menu_driver_pressed() == X70_MENU_DRIVER_WAITING) return FOCALIZED_STOCK_WAITING;
        stock_go(STOCK_IDLE);
        return FOCALIZED_STOCK_RESUME;
    }
    if (Focalized_stockRun.phase != STOCK_POSITIONING) return FOCALIZED_STOCK_RESUME;
    if (x70_menu_driver_switching_root()) {
        enum Focalized_StockStatus status = stock_root_step();
        if (status == FOCALIZED_STOCK_WAITING) return status;
        if (status != FOCALIZED_STOCK_ROOT_READY) {
            stock_go(STOCK_IDLE);
            return FOCALIZED_STOCK_RESUME;
        }
    }
    result = select_handoff();
    if (result > 0) return FOCALIZED_STOCK_WAITING;
    if (!result && !Focalized_stockRun.tab_rail && Focalized_stockRun.item &&
        Focalized_stockRun.item->stock_parent) {
        unsigned int setting = x70_menu_node_setting(Focalized_stockRun.item->stock_parent);
        uint32_t key = setting == Focalized_qualitySettings_x70_110[0] ? Focalized_stockRun.item->key : FM_ACTION_NONE;
        FM_StockSettingsPresenterShows(FM_StockSettingsBody(), quality_ref(), key);
    }
    if (!result && Focalized_stockRun.tab_rail) {
        stock_go(STOCK_PRESSING);
        result = x70_menu_driver_press(X70_MENU_DRIVER_ASCEND, Focalized_stockMenuNode()->parent_14);
        return result < 0 ? FOCALIZED_STOCK_FAILED : FOCALIZED_STOCK_WAITING;
    }
    stock_go(STOCK_IDLE);
    return FOCALIZED_STOCK_RESUME;
}

static void settle_live_view(void);

static int following(void)
{
    return stock_follow.phase == FOLLOW_MODE;
}

/* Following: stock takes the mode change once its operation controller,
 * record parameters and shots allow (Focalized_directRootMode), and
 * finishes it on its record state or SET-UP page; neither announces itself
 * with a scene or a frame while the app holds the display, so the session
 * looks again at the next tick until the limit. */
static int follow_wait(void)
{
    FM_FocalHost_schedule();
    return 1;
}

static int follow_stop(void)
{
    stock_follow.phase = FOLLOW_STOPPED;
    return 0;
}

static int follow_expired(void) { return Focalized_stockWaitOver(); }

static int playback_mode(enum Focalized_StockMode mode)
{
    return mode == FOCALIZED_STOCK_MODE_PLAYBACK || mode == FOCALIZED_STOCK_MODE_SETUP_PLAYBACK;
}

static enum Focalized_StockMode root_mode(const struct x70_menu_node *root,
                                         enum Focalized_StockMode from)
{
    if (root == FOCALIZED_X70_PLAYBACK_ROOT) return FOCALIZED_STOCK_MODE_PLAYBACK;
    if (root != &ui_setup_menu_node) return FOCALIZED_STOCK_MODE_RECORD;
    return playback_mode(from) ? FOCALIZED_STOCK_MODE_SETUP_PLAYBACK : FOCALIZED_STOCK_MODE_SETUP_RECORD;
}

static int stock_menu_mode_ready(const struct Focalized_StockState *state,
                                  enum Focalized_StockMode mode)
{
    int setup = mode == FOCALIZED_STOCK_MODE_SETUP_RECORD;
    enum Focalized_StockPage page = setup ? FOCALIZED_STOCK_PAGE_SETUP_MENU : FOCALIZED_STOCK_PAGE_REC_MENU;
    enum Focalized_StockRoot root = setup ? FOCALIZED_STOCK_ROOT_SETUP : FOCALIZED_STOCK_ROOT_SHOOTING;
    return state->mode == mode && state->page == page && state->root == root &&
        stock_active_in(state->screen) && Focalized_stockMenuOpen() && Focalized_stockMenuNode();
}

static int follow_mode_ready(const struct Focalized_StockState *state,
                             enum Focalized_StockMode mode)
{
    if (!stock_screen_session) return stock_menu_mode_ready(state, mode);
    if (state->mode != mode) return 0;
    switch (mode) {
    case FOCALIZED_STOCK_MODE_SETUP_RECORD:
    case FOCALIZED_STOCK_MODE_SETUP_PLAYBACK: return Focalized_stockSetupReady();
    case FOCALIZED_STOCK_MODE_PLAYBACK: return state->screen == FOCALIZED_STOCK_PLAYBACK;
    default: return state->screen == FOCALIZED_STOCK_SHOOTING;
    }
}

extern void ui_submit_record_view_mode_request(void);
extern int avout_send_display_triplet(const unsigned int *request);

/* Keep the display on when returning from SET-UP to Shooting. Fuji normally pairs the
 * menu display request with opening its cursor. Focalized owns the cursor,
 * so retain the normal record return and change only the display request. */
static int keep_shooting_menu_visible(const unsigned int *request)
{
    enum { MENU_DISPLAY = 0x81, NORMAL_DISPLAY = 0x82, RECORD_VIEW = 0xea };
    if (request[0] == NORMAL_DISPLAY && request[1] == RECORD_VIEW &&
        Focalized_sessionAppOpen() && stock_screen_session &&
        stock_follow.phase == FOLLOW_MODE && stock_follow.root == &ui_shooting_menu_node) {
        unsigned int menu[3] = { MENU_DISPLAY, RECORD_VIEW, request[2] };
        return avout_send_display_triplet(menu);
    }
    return avout_send_display_triplet(request);
}
FM_HOOK_CALL(ui_submit_record_view_mode_request, avout_send_display_triplet, 1, keep_shooting_menu_visible);

static int follow_mode_request(const struct x70_menu_node *want)
{
    if (stock_follow.root != want) {
        stock_follow.root = want;
        Focalized_stockWaitStart(FOLLOW_MODE_LIMIT_MS);
    }
    enum Focalized_DirectRoot root = FOCALIZED_DIRECT_ROOT_SHOOTING;
    if (want == &ui_setup_menu_node) root = FOCALIZED_DIRECT_ROOT_SETUP;
    else if (want == FOCALIZED_X70_PLAYBACK_ROOT) root = FOCALIZED_DIRECT_ROOT_PLAYBACK;
    if (Focalized_directRootMode(root, !stock_screen_session) != FOCALIZED_DIRECT_DONE)
        return follow_expired() ? follow_stop() : follow_wait();
    stock_follow.phase = FOLLOW_MODE;
    Focalized_stockWaitStart(FOLLOW_MODE_LIMIT_MS);
    return follow_wait();
}

unsigned int Focalized_sessionStockProgress(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return (unsigned int)READ(Focalized_stockRun.phase) | (unsigned int)stock_follow.phase << 4 |
        (unsigned int)state.mode << 8 | (unsigned int)state.screen << 12 |
        (unsigned int)state.page << 18 | (unsigned int)state.root << 24 |
        (unsigned int)state.depth << 28;
}

int Focalized_sessionStockReturnOwnScreen(void)
{
    struct Focalized_StockState state;
    if (!stock_screen_session || stock_follow.phase == FOLLOW_STOPPED) return 0;
    Focalized_stockClassify(&state);
    if (state.usb) return 0;
    if (state.mode == FOCALIZED_STOCK_MODE_SETUP_RECORD)
        return follow_mode_request(&ui_shooting_menu_node);
    if (state.mode == FOCALIZED_STOCK_MODE_SETUP_PLAYBACK)
        return follow_mode_request(FOCALIZED_X70_PLAYBACK_ROOT);
    return 0;
}

int Focalized_sessionStockTransitionSound(const struct x70_menu_node *previous)
{
    /* Closing the native menu left by SET-UP supplies the CUSTOM click. */
    if (!stock_screen_session && Focalized_customWbActive() && Focalized_stockMenuOpen())
        return 1;
    const struct x70_menu_node *selected = Focalized_sessionStockSelectionRoot();
    struct Focalized_StockState state;
    if (!previous || !selected || previous == selected || stock_follow.phase == FOLLOW_STOPPED)
        return 0;
    /* Playback's native key handler used to submit the SET-UP click itself. */
    if (stock_screen_session && previous == FOCALIZED_X70_PLAYBACK_ROOT)
        return 0;
    if (stock_follow.phase == FOLLOW_MODE)
        return stock_follow.root != selected;
    Focalized_stockClassify(&state);
    return state.mode == root_mode(previous, state.mode);
}

int Focalized_sessionStockFollowRoot(int start)
{
    struct Focalized_StockState state;
    const struct x70_menu_node *want;
    Focalized_stockClassify(&state);
    switch (stock_follow.phase) {
    case FOLLOW_MODE:
        if (!follow_mode_ready(&state, root_mode(stock_follow.root, state.mode)))
            return follow_expired() ? follow_stop() : follow_wait();
        if (!stock_screen_session) {
            Focalized_stockNeutral(Focalized_stockMenuNode(), Focalized_stockMenuDepth(), Focalized_stockMenuRow());
            Focalized_stockRun.parent = Focalized_stockRun.neutral;
        }
        stock_follow.phase = FOLLOW_IDLE;
        stock_follow.root = 0;
        break;
    case FOLLOW_STOPPED:
        return 0;
    case FOLLOW_IDLE:
        break;
    }
    if (!start || READ(Focalized_stockRun.phase) != STOCK_IDLE || Focalized_openMenuPending() ||
        Focalized_networkOperationActive() || Focalized_focusAreaActive() ||
        !(want = Focalized_sessionStockSelectionRoot())) return 0;
    if (stock_screen_session && stock_follow.display_slider != FM_MENU_NONE && want == &ui_setup_menu_node)
        want = playback_mode(state.mode) ? FOCALIZED_X70_PLAYBACK_ROOT : &ui_shooting_menu_node;
    if (state.mode == root_mode(want, state.mode) ||
        (state.mode != FOCALIZED_STOCK_MODE_RECORD && state.mode != FOCALIZED_STOCK_MODE_SETUP_RECORD &&
         !(stock_screen_session && playback_mode(state.mode)))) {
        stock_follow.root = 0;
        return 0;
    }
    if (!follow_mode_ready(&state, state.mode) &&
        (stock_screen_session || (state.screen != FOCALIZED_STOCK_MENU && state.screen != FOCALIZED_STOCK_MENU_PAGE)))
        return 0;
    return follow_mode_request(want);
}

void Focalized_sessionStockCancelHandoff(void)
{
    if (stock_follow.phase != FOLLOW_IDLE) x70_menu_driver_reset();
    /* A closing Focalized session still owes Fuji the in-flight mode change. */
    if (!stock_screen_session || stock_follow.phase != FOLLOW_MODE ||
        READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSED) {
        stock_follow.phase = FOLLOW_IDLE;
        stock_follow.root = 0;
    }
    stock_go(STOCK_IDLE);
    x70_menu_driver_reset();
    Focalized_stockRun.item = 0;
    Focalized_sessionRootClear();
    settle_live_view();
}

enum Focalized_StockStatus Focalized_sessionStockRestore(void)
{
    int result = x70_menu_driver_restore(Focalized_stockRun.neutral, &Focalized_stockRun.neutral_row);
    if (!result) Focalized_sessionStockCancelHandoff();
    return result < 0 ? FOCALIZED_STOCK_FAILED : result ? FOCALIZED_STOCK_WAITING : FOCALIZED_STOCK_RESUME;
}
/* Preserve the root occurrence selected by GL before stock saves MENUCOM_ITEM.
 * Descendants carry their explicit native parent occurrences, so a shared
 * child descriptor cannot substitute another row with the same node. */
static int remember_selection(void)
{
    const struct Focalized_MenuItem *item;
    unsigned int tab_rail;
    if (!Focalized_stockMenuOpen() || Focalized_stockMenuNode() != Focalized_stockRun.neutral)
        return 0;
    item = Focalized_sessionSelection(&tab_rail);
    if (!item) return 0;
    /* Presented pages keep logical child identities. The driver resolves
     * the row owner's native descriptor before moving stock's cursor. */
    for (unsigned int index = 0; index < item->native_parent_count; ++index) {
        const struct Focalized_NativeParent *parent = &item->native_parents[index];
        if (parent->parent == Focalized_stockRun.neutral)
            return FM_menuDriverSelect(Focalized_stockRun.neutral, parent->key, parent->node);
    }
    if (item->stock_parent == Focalized_stockRun.neutral)
        return FM_menuDriverSelect(Focalized_stockRun.neutral, item->key, item->stock_node);
    /* The app can show a root other than the one stock's menu is on (its tab
     * rail moved without stock's cursor). Stock's close would save the
     * neutral root's row; save the row the app shows for its own root, where
     * MENU opens it next. */
    const struct x70_menu_node *root = item->stock_parent;
    if (Focalized_topRoot(root)) {
        Focalized_stockMenuSaveRow((unsigned int)root->index_0, item->key);
        /* Stock's close saves its neutral cursor row. The app moved the
         * shown rows without moving that cursor, so keep the row stock had
         * saved before this session opened it. */
        if (!Focalized_stockRun.saved_row_held) {
            Focalized_stockRun.saved_row_root = (unsigned int)Focalized_stockRun.neutral->index_0;
            Focalized_stockRun.saved_row_key =
                Focalized_stockMenuSavedRow(Focalized_stockRun.saved_row_root);
            Focalized_stockRun.saved_row_held = 1;
        }
    }
    return 0;
}

void Focalized_sessionStockRestoreSavedRow(void)
{
    const struct x70_menu_node *node = Focalized_stockMenuNode();
    FM_StockSettingsPresenterList(FM_StockSettingsBody(), quality_ref(), Focalized_stockMenuOpen() && node &&
        x70_menu_node_setting(node) == Focalized_qualitySettings_x70_110[0]);
    /* Stock saves its cursor's row as its menu closes: the held row goes in
     * after that. */
    if (!Focalized_stockRun.saved_row_held || x70_menu_closing() || Focalized_stockMenuOpen()) return;
    Focalized_stockRun.saved_row_held = 0;
    Focalized_stockMenuSaveRow(Focalized_stockRun.saved_row_root, Focalized_stockRun.saved_row_key);
}

/* The app's row of its root becomes the row stock saved for that root, so
 * MENU opens there next in either style. Only while stock's menu is closed:
 * an open one saves its own cursor's row as it closes. */
void Focalized_sessionStockSaveSelection(void)
{
    unsigned int tab_rail, index;
    const struct Focalized_MenuItem *item = Focalized_sessionSelection(&tab_rail);
    if (!item || Focalized_stockMenuOpen() || x70_menu_closing()) return;
    for (index = 0; index <= item->native_parent_count; ++index) {
        const struct x70_menu_node *root = index < item->native_parent_count ?
            item->native_parents[index].parent : item->stock_parent;
        if (Focalized_topRoot(root)) {
            Focalized_stockMenuSaveRow((unsigned int)root->index_0, index < item->native_parent_count ?
                item->native_parents[index].key : item->key);
            return;
        }
    }
}

/* A row whose command closes the menu ran without moving stock's cursor,
 * and stock's close saves the row that cursor is on: the app's row is saved
 * once stock has closed, so MENU reopens there. */
void Focalized_sessionStockHoldSelection(void)
{
    unsigned int tab_rail;
    const struct Focalized_MenuItem *item = Focalized_sessionSelection(&tab_rail);
    const struct x70_menu_node *root = item ? item->stock_parent : 0;
    if (!x70_menu_closing() && Focalized_stockMenuOpen()) return;
    if (Focalized_stockRun.saved_row_held || !Focalized_topRoot(root)) return;
    Focalized_stockRun.saved_row_root = (unsigned int)root->index_0;
    Focalized_stockRun.saved_row_key = item->key;
    Focalized_stockRun.saved_row_held = 1;
}

/* The shutter closes stock's menu itself: first select the app's row in it,
 * so stock saves that row and MENU reopens there. */
void Focalized_sessionStockKeepSelection(void)
{
    if (Focalized_SessionState() != FOCALIZED_SESSION_OPEN || Focalized_sessionStockActivationPending() ||
        Focalized_sessionStockReplaying()) return;
    /* A row's x70_menu_close is already stepping stock's cursor out. */
    if (x70_menu_closing()) {
        Focalized_sessionStockHoldSelection();
        return;
    }
    (void)remember_selection();
}

enum Focalized_StockStatus Focalized_sessionStockClose(void)
{
    if (x70_menu_driver_failed()) return FOCALIZED_STOCK_FAILED;
    if (Focalized_sessionStockActivationPending()) return FOCALIZED_STOCK_WAITING;
    /* Stock drops keys while a playback operation runs (a direct PROTECT
     * ALL's file work, a direct ERASE ALL FRAMES from its request on): its
     * menu closes once it takes keys again. */
    if (!x70_menu_driver_ready()) {
        FM_FocalHost_schedule();
        return FOCALIZED_STOCK_WAITING;
    }
    if (remember_selection()) return FOCALIZED_STOCK_FAILED;
    int result = x70_menu_close();
    return result < 0 ? FOCALIZED_STOCK_FAILED : result ? FOCALIZED_STOCK_WAITING : FOCALIZED_STOCK_RESUME;
}

/* The row's own key: CONFIRM on an operation, DESCEND into a page. The
 * driver reports when stock has processed it. */
static enum Focalized_StockStatus activate_handoff(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    Focalized_stockRun.identity = state.identity;
    enum x70_menu_driver_key key = !Focalized_stockRun.item->stock_node || Focalized_stockRun.item->stock_node->value_4 == 5 ?
        X70_MENU_DRIVER_CONFIRM : X70_MENU_DRIVER_DESCEND;
    stock_go(STOCK_PRESSING);
    return x70_menu_driver_press(key, 0) == X70_MENU_DRIVER_FAILED ? FOCALIZED_STOCK_FAILED : FOCALIZED_STOCK_WAITING;
}

void Focalized_sessionStockOpen(enum Focalized_DirectOpening opening)
{
    Focalized_stockRun.item = 0;
    Focalized_sessionRootClear();
    stock_go(STOCK_OPENING);
    Focalized_stockOpeningStart(opening);
}

enum Focalized_StockSource Focalized_sessionStockSource(enum Focalized_DirectOpening opening,
                                                        const struct Focalized_StockState *state)
{
    const int held = FM_FocalHost_keysHeld();
    if (stock_active_in(state->screen) && !held && !x70_menu_closing() &&
        Focalized_sessionStockClose() == FOCALIZED_STOCK_FAILED) return FOCALIZED_STOCK_SOURCE_FAILED;
    int ready = state->screen == FOCALIZED_STOCK_SHOOTING ||
        (opening == FOCALIZED_DIRECT_OPENING_WIRELESS &&
         state->screen == FOCALIZED_STOCK_PLAYBACK && x70_menu_driver_ready());
#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
    if (Focalized_directPcSetup(opening)) ready = Focalized_stockSetupReady();
#endif
    if (ready) return FOCALIZED_STOCK_SOURCE_READY;
    /* Stock drops keys while a playback operation's file work runs
     * (Focalized_sessionStockClose looks again each tick). */
    return held || !x70_menu_driver_ready() ? FOCALIZED_STOCK_SOURCE_PAUSED : FOCALIZED_STOCK_SOURCE_COMING;
}

/* The driver presses MENU once stock takes keys. */
static enum Focalized_StockStatus open_stock_menu(void)
{
    stock_go(STOCK_MENU_OPENING);
    Focalized_stockWaitStart(FOCALIZED_STOCK_OPENING_LIMIT_MS);
    x70_menu_driver_reset();
    return x70_menu_driver_press(X70_MENU_DRIVER_CONFIRM, 0) < 0 ?
        FOCALIZED_STOCK_FAILED : FOCALIZED_STOCK_WAITING;
}

/* STOCK_MENU_OPENING: once stock's menu shows, the session stands on it, as
 * a session MENU opened over stock's menu. Its root is the neutral cursor;
 * a row under the other root switches there first. A recovery then
 * positions (Focalized_sessionStockRecoveryStep); a handoff opens the row. */
static enum Focalized_StockStatus menu_opened_step(const struct Focalized_StockState *state)
{
    const struct x70_menu_node *root;
    int result = x70_menu_driver_pressed();
    if (result == X70_MENU_DRIVER_FAILED) return FOCALIZED_STOCK_FAILED;
    int ready = result != X70_MENU_DRIVER_WAITING && stock_active_in(state->screen) && Focalized_stockMenuNode();
    if (stock_follow.root) {
        if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_HANDING_OFF &&
            (!FM_GLDisplay_hidden(FM_FocalRenderer_glDisplay()) || FM_FocalHost_keysHeld())) {
            /* GL hides before stock draws its frame, and the person's
             * release steps the session; the wait's wake does when neither
             * comes. */
            return Focalized_stockWaitStep(FM_FocalHost_keysHeld());
        }
        ready = stock_menu_mode_ready(state, root_mode(stock_follow.root, state->mode));
        if (ready) stock_follow.root = 0;
    }
    if (!ready) return Focalized_stockWaitStep(0);
    stock_screen_session = 0;
    Focalized_stockNeutral(Focalized_stockMenuNode(), Focalized_stockMenuDepth(), Focalized_stockMenuRow());
    Focalized_stockRun.parent = Focalized_stockRun.neutral;
    root = Focalized_rootAbove(Focalized_stockRun.item ? Focalized_stockRun.item->stock_parent : 0);
    if (root && root != Focalized_stockRun.neutral) {
        stock_go(STOCK_POSITIONING);
        return Focalized_sessionRootRequest(root) ? FOCALIZED_STOCK_WAITING : FOCALIZED_STOCK_FAILED;
    }
    if (Focalized_stockRun.item == &Focalized_stockRun.recovery) {
        stock_go(STOCK_POSITIONING);
        return FOCALIZED_STOCK_WAITING;
    }
    return Focalized_sessionStockBeginHandoff();
}

enum Focalized_StockStatus Focalized_sessionStockBeginHandoff(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (stock_screen_session && !stock_active_in(state.screen)) {
        if (Focalized_sessionStockFollowRoot(0) || Focalized_sessionStockReturnOwnScreen())
            return FOCALIZED_STOCK_WAITING;
        return open_stock_menu();
    }
    stock_go(STOCK_POSITIONING);
    if (x70_menu_driver_switching_root()) return FOCALIZED_STOCK_WAITING;
    x70_menu_driver_reset();
    int result = select_handoff();
    /* A row stock cannot reach: GL takes the display back. */
    if (result < 0) return FOCALIZED_STOCK_RESUME;
    return result ? FOCALIZED_STOCK_WAITING : activate_handoff();
}

/* Stock is back where the switch started: on the hosted page that opened
 * the row, or on the row's parent or the neutral cursor at the same page. */
static int stock_returned(const struct Focalized_StockState *state)
{
    const struct x70_menu_node *node = Focalized_stockMenuNode();
    const struct x70_menu_item *opener = x70_menu_page_opener();
    const struct x70_menu_item *page = opener && opener->open_page ? opener->open_page : opener;
    /* Stock can finish entering its root scene only after GL uncovers it.
     * A settled root and the cursor identify that return even when its scene
     * differs from the one activation saw beneath the app. */
    return page && page->page && x70_menu_item_node(page) == Focalized_stockRun.parent ?
        node == Focalized_stockRun.parent && !x70_menu_page_suspended() :
        (state->screen == FOCALIZED_STOCK_MENU || state->identity == Focalized_stockRun.identity) &&
        (node == Focalized_stockRun.parent || node == Focalized_stockRun.neutral);
}

#ifdef FOCALIZED_WPS_PRESENTATION_ADDRESS
static X70_SHARED struct {
    enum Focalized_DirectOpening opening;
    unsigned int deadline;
    FM_FocalMark launch_revision;
    unsigned char started, entered, cancel_requested, shortcut;
    struct Focalized_NetworkPanel panel;
} network_operation;
static X70_SHARED unsigned int network_shortcut_posted;

extern void ui_backup_get_setting_text_forward(unsigned int setting, char *text,
                                                unsigned int bytes, int profile);

const struct Focalized_NetworkPanel *Focalized_networkOperationView(void)
{
    return READ(network_operation.opening) ? &network_operation.panel : 0;
}

static void begin_network_operation(enum Focalized_DirectOpening opening, FM_MenuId parent, int shortcut)
{
    enum Focalized_NetworkKind kind = FOCALIZED_NETWORK_WIRELESS;
    if (opening == FOCALIZED_DIRECT_OPENING_PC_SAVE_SETUP) kind = FOCALIZED_NETWORK_PC_SETUP;
    else if (Focalized_directPcSetup(opening)) kind = FOCALIZED_NETWORK_PC_MANUAL;
    else if (opening == FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK) kind = FOCALIZED_NETWORK_PC_BACKUP;
    else if (opening == FOCALIZED_DIRECT_OPENING_INSTAX) kind = FOCALIZED_NETWORK_INSTAX;
    network_operation.panel = (struct Focalized_NetworkPanel){
        .parent = parent, .kind = kind};
    network_operation.deadline = FM_FocalHost_timestampMs() + FOLLOW_MODE_LIMIT_MS;
    network_operation.started = network_operation.entered = network_operation.cancel_requested = 0;
    network_operation.shortcut = shortcut;
    WRITE(network_operation.opening, opening);
    FM_FocalHost_changed();
    network_operation.launch_revision = FM_FocalHost_requestedMark();
}

int Focalized_networkOperationBegin(enum Focalized_DirectOpening opening)
{
    if (!stock_screen_session || !Focalized_sessionAppOpen() || Focalized_networkOperationActive() ||
        (opening != FOCALIZED_DIRECT_OPENING_WIRELESS &&
         opening != FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK &&
         opening != FOCALIZED_DIRECT_OPENING_INSTAX &&
         !Focalized_directPcSetup(opening))) return 0;
    begin_network_operation(opening, FM_StockMenu_id(Focalized_sessionStockSelectionRoot()), 0);
    Focalized_sessionStockHoldSelection();
    return 1;
}

static int open_network_shortcut(enum Focalized_DirectOpening opening)
{
    struct Focalized_AppOpening place;
    int opened = 0;
    if (Focalized_SessionState() == FOCALIZED_SESSION_CLOSED &&
        Focalized_sessionStockSettledOnOwnScreen() &&
        !Focalized_sessionStockPrimePlace(&place)) {
        const struct x70_menu_node *root = Focalized_sessionStockOpeningRoot();
        if (!Focalized_sessionOpenAt(place, root, 0)) {
            begin_network_operation(opening, FM_StockMenu_id(root), 1);
            opened = 1;
        }
    }
    __sync_lock_release(&network_shortcut_posted);
    return opened;
}

static void open_wireless_shortcut(void)
{
    open_network_shortcut(FOCALIZED_DIRECT_OPENING_WIRELESS);
}

/* The menu row starts wireless once it owns the display. Returns whether it
 * took the request, with the mode stock's selector would answer. */
static int select_wireless_operation(int *mode)
{
    enum { WIRELESS_MODE = 7 };
    if (!Focalized_fujimodStyle() || Focalized_SessionState() != FOCALIZED_SESSION_CLOSED ||
        !Focalized_sessionStockSettledOnOwnScreen()) return 0;
    *mode = WIRELESS_MODE;
    if (!__sync_bool_compare_and_swap(&network_shortcut_posted, 0, 1)) return 1;
    if (!x70_menu_post(open_wireless_shortcut)) return 1;
    __sync_lock_release(&network_shortcut_posted);
    *mode = 0;
    return 1;
}

#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
enum { EXWIFI_PC_BACKUP = 4 };
extern void ui_exwifi_init(int operation);
extern void ui_clear_policy_110c0_and_10650(void);
extern void focalized_exwifi_init_stock(int operation);
__asm__(".pushsection .text.focalized_exwifi_init_stock,\"ax\"\n"
        ".arm\n.balign 4\n.global focalized_exwifi_init_stock\n"
        "focalized_exwifi_init_stock:\n"
        "stmdb sp!,{r4,r5,r11,lr}\n"
        "b ui_exwifi_init+4\n.popsection\n");

static void open_pc_save_shortcut(void)
{
    if (!open_network_shortcut(FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK))
        ui_clear_policy_110c0_and_10650();
}

static void exwifi_init_with_presenter(int operation)
{
    /* The Fn dispatcher has already accepted the backup and loaded its records.
     * Wait to initialize EXWIFI until the presenter owns the display. */
    if (operation != EXWIFI_PC_BACKUP || !Focalized_fujimodStyle() ||
        Focalized_SessionState() != FOCALIZED_SESSION_CLOSED ||
        !Focalized_sessionStockSettledOnOwnScreen() ||
        Focalized_sessionStockOpeningRoot() != FOCALIZED_X70_PLAYBACK_ROOT) {
        focalized_exwifi_init_stock(operation);
        return;
    }

    if (__sync_bool_compare_and_swap(&network_shortcut_posted, 0, 1) &&
        x70_menu_post(open_pc_save_shortcut)) {
        __sync_lock_release(&network_shortcut_posted);
        ui_clear_policy_110c0_and_10650();
    }
}
FM_HOOK_INSN((unsigned int)&ui_exwifi_init, exwifi_init_with_presenter, 0xe92d4830);
#endif

int Focalized_networkOperationNativeKey(const struct Focal_Event *event)
{
    if (!Focalized_networkOperationActive() || !READ(network_operation.started)) return 0;
    if (event && event->kind == FOCAL_BACK && Focalized_directPcSetup(network_operation.opening)) {
        struct Focalized_StockState state;
        Focalized_stockClassify(&state);
        if (state.page == FOCALIZED_STOCK_PAGE_WPS)
            WRITE(network_operation.cancel_requested, 1);
    }
    return 1;
}

static void network_camera_name(char *name, unsigned int capacity)
{
    unsigned int size = ui_setting_get_current_profile_value_forward(FOCALIZED_SETP_WLAN_SSID_LENGTH, 0);
    if (size >= capacity) size = capacity - 1;
    if (size) ui_backup_get_setting_text_forward(FOCALIZED_SETP_WLAN_SSID, name, size, 0);
}

static void network_copy_text(char destination[33], const volatile char *source)
{
    if (!source) return;
    for (unsigned int i = 0; i < 32; ++i) {
        destination[i] = source[i];
        if (!destination[i]) break;
    }
}

/* playback/engine/playback_text_editor.c: accept_playback_text_editor
 * consumes key 42 and the active counted field on OK. Keep edits local until
 * SET so BACK leaves Fuji's original field intact. */
struct pc_network_editor {
    unsigned char scroll, highlight, reserved[14];
    unsigned int key;
    unsigned char padding[16], ssid_cursor;
    char ssid[33];
    unsigned char gap[6], password_cursor;
    char password[64];
};
_Static_assert(__builtin_offsetof(struct pc_network_editor, ssid) == 0x25, "SSID field");
_Static_assert(__builtin_offsetof(struct pc_network_editor, password) == 0x4d, "password field");

static volatile struct pc_network_editor *network_editor(void)
{
    return (volatile struct pc_network_editor *)(FOCALIZED_WPS_PRESENTATION_ADDRESS - 4 + 0x468);
}

static int network_text_valid(const char *text) { return text[0] != 0; }

static int network_text_open(enum Focalized_NetworkPage page);

static void network_text_done(const char *text)
{
    enum Focalized_NetworkPage page = network_operation.panel.page;
    if (!Focalized_networkOperationActive() || !Focalized_sessionMenuOpen() ||
        !Focalized_networkEditing(page)) return;
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    int password = page == FOCALIZED_NETWORK_PASSWORD;
    if (state.page != (password ? FOCALIZED_STOCK_PAGE_NETWORK_PASSWORD :
                                 FOCALIZED_STOCK_PAGE_NETWORK_SSID)) return;
    if (text) {
        volatile struct pc_network_editor *editor = network_editor();
        volatile char *field = password ? editor->password : editor->ssid;
        unsigned int limit = password ? sizeof editor->password : sizeof editor->ssid;
        unsigned int length = strlen(text);
        for (unsigned int i = 0; i < limit; ++i) field[i] = i < length ? text[i] : 0;
        if (password) editor->password_cursor = length;
        else editor->ssid_cursor = length;
        editor->key = 42;
    }
    if (x70_menu_driver_send_key(text ? X70_MENU_DRIVER_CONFIRM : X70_MENU_DRIVER_BACK))
        (void)network_text_open(page);
}

static int network_text_open(enum Focalized_NetworkPage page)
{
    int password = page == FOCALIZED_NETWORK_PASSWORD;
    const volatile struct pc_network_editor *editor = network_editor();
    const volatile char *field = password ? editor->password : editor->ssid;
    unsigned int maximum = (password ? sizeof editor->password : sizeof editor->ssid) - 1;
    char initial[FM_TEXT_ENTRY_MAX + 1];
    unsigned int i = 0;
    while (i < maximum && field[i] >= ' ' && field[i] <= '~') {
        initial[i] = field[i];
        ++i;
    }
    initial[i] = 0;
    return FM_TextEntry_open(&(struct FM_TextEntryRequest){
        .title = password ? "ENTER PASSWORD" : "ENTER SSID", .action = "SET",
        .initial = initial, .maximum = maximum,
        .validate = network_text_valid, .done = network_text_done});
}

static int pc_network_panel(enum Focalized_StockPage page, struct Focalized_NetworkPanel *panel)
{
    const volatile unsigned int *method = (const volatile unsigned int *)FOCALIZED_WPS_PRESENTATION_ADDRESS;
    if (page == FOCALIZED_STOCK_PAGE_WPS) {
        panel->page = FOCALIZED_NETWORK_WPS_BUTTON;
        if (*method == 2) {
            const volatile char *pin = (const volatile char *)(method + 1);
            panel->page = FOCALIZED_NETWORK_WPS_PIN;
            for (unsigned int i = 0; i < 8; ++i) panel->detail[i] = pin[i];
        }
        return 1;
    }
    if (page == FOCALIZED_STOCK_PAGE_WPS_ERROR) {
        panel->page = READ(network_operation.cancel_requested) ?
            FOCALIZED_NETWORK_WPS_CANCELLED : FOCALIZED_NETWORK_WPS_FAILED;
        return 1;
    }
#if defined(FOCALIZED_PC_PROFILES_POINTER) && defined(FOCALIZED_PC_CAMERA_SNAPSHOT)
    static const enum Focalized_NetworkPage views[FOCALIZED_STOCK_PAGE_COUNT] = {
        [FOCALIZED_STOCK_PAGE_WPS_CONNECT] = FOCALIZED_NETWORK_WPS_CONNECT,
        [FOCALIZED_STOCK_PAGE_WPS_CONFIRM] = FOCALIZED_NETWORK_WPS_CONFIRM,
        [FOCALIZED_STOCK_PAGE_WPS_REGISTERING] = FOCALIZED_NETWORK_WPS_REGISTERING,
        [FOCALIZED_STOCK_PAGE_WPS_REGISTERED] = FOCALIZED_NETWORK_WPS_REGISTERED,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_DESTINATIONS] = FOCALIZED_NETWORK_PC_SAVE_DESTINATIONS,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_ERROR] = FOCALIZED_NETWORK_PC_SAVE_ERROR,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_CONNECT] = FOCALIZED_NETWORK_PC_SAVE_CONNECT,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_SEARCH] = FOCALIZED_NETWORK_PC_SAVE_SEARCH,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_CONFIRM] = FOCALIZED_NETWORK_PC_SAVE_CONFIRM,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_CHECKING] = FOCALIZED_NETWORK_PC_SAVE_CHECKING,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_SAVING] = FOCALIZED_NETWORK_PC_SAVE_SAVING,
        [FOCALIZED_STOCK_PAGE_PC_SAVE_COMPLETE] = FOCALIZED_NETWORK_PC_SAVE_COMPLETE,
    };
    enum {
        ROUTER_NAME = 0x10, SELECTED_ROUTER = 0x420, PC_PROFILE_INDEX = 0x428,
        TRANSFER_OPERATION = 0x440, ALTERNATE_ROUTER_NAME = 0x48d,
        SCAN_ROUTER_NAMES = 0x78, SCAN_ROUTER_BYTES = 0x34, SCAN_ROUTER_LIMIT = 18,
        SAVED_ROUTER_NAMES = 0x600, SAVED_ROUTER_BYTES = 108, SAVED_ROUTER_LIMIT = 10,
        ROUTER_COUNT = 0x434, ROUTER_WINDOW_FIRST = 0x4fc, ROUTER_SCANNING = 0x500,
        SECURITY_SELECTION = 0x43c,
        PC_NAME_BYTES = 38,
        REGISTERED_PC_COUNT = 0x478, REGISTERED_PC_NAMES = 0x47c,
        REGISTERED_PC_LIMIT = FOCALIZED_PC_DESTINATION_COUNT, PC_DESTINATION_LIMIT = 12,
        PC_DESTINATION_NAMES_BYTES = PC_DESTINATION_LIMIT * PC_NAME_BYTES,
        PC_DESTINATION_COUNT = 0x438,
        PC_TRANSFER_PROGRESS = 0x564,
    };

    /* The PIN method is the second word of Fuji's transfer display values. */
    const volatile unsigned char *values = (const volatile unsigned char *)(method - 1);
    switch (page) {
    case FOCALIZED_STOCK_PAGE_NETWORK_ROUTER: {
        panel->page = FOCALIZED_NETWORK_ROUTER;
        panel->scanning = *(const volatile unsigned int *)(values + ROUTER_SCANNING) != 0;
        const unsigned int count = *(const volatile unsigned int *)(values + ROUTER_COUNT);
        const unsigned int first = values[ROUTER_WINDOW_FIRST];
        const unsigned int current = values[SELECTED_ROUTER];
        if (panel->scanning || first >= count || first >= SCAN_ROUTER_LIMIT) return 1;
        for (unsigned int i = first; i < count && i < SCAN_ROUTER_LIMIT &&
             panel->destination_count < FOCALIZED_PC_DESTINATION_COUNT; ++i) {
            if (i == current) panel->destination_index = panel->destination_count;
            network_copy_text(panel->destinations[panel->destination_count++],
                (const volatile char *)values + SCAN_ROUTER_NAMES + i * SCAN_ROUTER_BYTES);
        }
        return 1;
    }
    case FOCALIZED_STOCK_PAGE_NETWORK_SECURITY:
        panel->page = FOCALIZED_NETWORK_SECURITY;
        panel->destination_index = values[SECURITY_SELECTION];
        return 1;
    case FOCALIZED_STOCK_PAGE_NETWORK_SSID:
    case FOCALIZED_STOCK_PAGE_NETWORK_PASSWORD:
        panel->page = page == FOCALIZED_STOCK_PAGE_NETWORK_PASSWORD ?
            FOCALIZED_NETWORK_PASSWORD : FOCALIZED_NETWORK_SSID;
        return 1;
    case FOCALIZED_STOCK_PAGE_NETWORK_SCAN:
        panel->page = FOCALIZED_NETWORK_SCAN;
        return 1;
    default:
        break;
    }
    panel->page = views[page];
    if (panel->page == FOCALIZED_NETWORK_STARTING) return 0;
    if (page == FOCALIZED_STOCK_PAGE_PC_SAVE_DESTINATIONS) {
        const volatile char *names = (const volatile char *)values - PC_DESTINATION_NAMES_BYTES;
        const unsigned int count = *(const volatile unsigned int *)(values + PC_DESTINATION_COUNT);
        panel->destination_count = count > FOCALIZED_PC_DESTINATION_COUNT ? FOCALIZED_PC_DESTINATION_COUNT : count;
        panel->destination_index = values[PC_PROFILE_INDEX];
        for (unsigned int i = 0; i < panel->destination_count; ++i)
            network_copy_text(panel->destinations[i], names + i * PC_NAME_BYTES);
        return 1;
    }
    if (page == FOCALIZED_STOCK_PAGE_PC_SAVE_ERROR) {
        panel->error = values[-4];
        return 1;
    }
    const volatile unsigned char *router = values + ROUTER_NAME;
    if (page == FOCALIZED_STOCK_PAGE_WPS_CONNECT) {
        if (*(method - 1) == 2) panel->page = FOCALIZED_NETWORK_WPS_SEARCH;
        else if (*(method - 1) == 1) {
            unsigned int selection = values[SELECTED_ROUTER];
            if (*(const volatile unsigned int *)(values + TRANSFER_OPERATION) == 3)
                router = values + ALTERNATE_ROUTER_NAME;
            else if (selection < SCAN_ROUTER_LIMIT)
                router = values + SCAN_ROUTER_NAMES + selection * SCAN_ROUTER_BYTES;
        }
    } else if (page == FOCALIZED_STOCK_PAGE_PC_SAVE_CONNECT && !router[0]) {
        unsigned int selection = values[SELECTED_ROUTER];
        if (selection < SAVED_ROUTER_LIMIT)
            router = values - SAVED_ROUTER_NAMES + selection * SAVED_ROUTER_BYTES;
    }
    network_copy_text(panel->camera_name, (const volatile char *)FOCALIZED_PC_CAMERA_SNAPSHOT);
    network_copy_text(panel->router_name, (const volatile char *)router);
    unsigned int index = values[PC_PROFILE_INDEX];
    const volatile unsigned char *profiles =
        *(const volatile unsigned char *volatile *)FOCALIZED_PC_PROFILES_POINTER;
    if (page >= FOCALIZED_STOCK_PAGE_WPS_CONFIRM && page <= FOCALIZED_STOCK_PAGE_WPS_REGISTERED &&
        profiles && index < REGISTERED_PC_LIMIT) {
        unsigned int count = *(const volatile unsigned int *)(profiles + REGISTERED_PC_COUNT);
        if (index < count)
            network_copy_text(panel->detail, (const volatile char *)profiles + REGISTERED_PC_NAMES +
                              index * PC_NAME_BYTES);
        panel->more_destinations = count > 1;
    } else if (page >= FOCALIZED_STOCK_PAGE_PC_SAVE_SEARCH && index < PC_DESTINATION_LIMIT) {
        network_copy_text(panel->detail, (const volatile char *)values - PC_DESTINATION_NAMES_BYTES +
                          index * PC_NAME_BYTES);
    }
    if (page == FOCALIZED_STOCK_PAGE_PC_SAVE_SAVING && profiles)
        network_copy_text(panel->progress, (const volatile char *)profiles + PC_TRANSFER_PROGRESS);
    return 1;
#else
    return 0;
#endif
}

#ifdef FOCALIZED_WIRELESS_CONFIRM_OFFSET
extern struct shared_frame_policy frame_policy;

static int wireless_transfer_panel(enum Focalized_StockPage page, struct Focalized_NetworkPanel *panel)
{
    const volatile unsigned char *policy = (const volatile unsigned char *)&frame_policy;
    const unsigned int function = *(const volatile unsigned int *)(policy + FOCALIZED_WLAN_FUNCTION_OFFSET);
    /* Fuji's SINGLE, MULTI, PHOTO_VIEWER and GET_GPS_INFO are functions 1–4. */
    if (function <= FOCALIZED_WIRELESS_LOCATION) panel->wireless_function = function;
    switch (page) {
    case FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_CONFIRM:
        panel->page = FOCALIZED_NETWORK_TRANSFER_CONFIRM;
        panel->transfer_accepted = *(const volatile int *)(policy + FOCALIZED_WIRELESS_CONFIRM_OFFSET) == 1;
        return 1;
    case FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_PHOTO:
        panel->page = FOCALIZED_NETWORK_TRANSFER_PHOTO;
        return 1;
    case FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_RUNNING:
        panel->page = FOCALIZED_NETWORK_TRANSFER_RUNNING;
        network_camera_name(panel->camera_name, sizeof(panel->camera_name));
        break;
    case FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_FINISHED:
        panel->page = FOCALIZED_NETWORK_TRANSFER_FINISHED;
        break;
    case FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_ERROR: {
        enum { APP_RECOGNIZED = 0x34 / 4, APP_COMPATIBLE = 0x38 / 4 };
        const volatile unsigned int *peer =
            *(const volatile unsigned int *volatile *)FOCALIZED_WIRELESS_PEER_POINTER;
        panel->page = FOCALIZED_NETWORK_TRANSFER_ERROR;
        if (!panel->wireless_function && function != 10) return 1;
        if (peer && !peer[APP_RECOGNIZED])
            panel->wireless_error = FOCALIZED_WIRELESS_APP_UNSUPPORTED;
        else if (peer && !peer[APP_COMPATIBLE])
            panel->wireless_error = FOCALIZED_WIRELESS_APP_OUTDATED;
        else if (panel->wireless_function == FOCALIZED_WIRELESS_LOCATION)
            panel->wireless_error = FOCALIZED_WIRELESS_LOCATION_UNAVAILABLE;
        return 1;
    }
    default: return 0;
    }
    if (panel->wireless_function == FOCALIZED_WIRELESS_SEND_MULTIPLE) {
        enum { COMPLETED_OFFSET = 12 };
        const volatile unsigned char *counts =
            *(const volatile unsigned char *volatile *)FOCALIZED_WIRELESS_COUNT_POINTER;
        if (counts) {
            const unsigned int total = *(const volatile unsigned short *)(counts + FOCALIZED_WIRELESS_COUNT_OFFSET);
            const unsigned int sent = *(const volatile unsigned short *)(counts + FOCALIZED_WIRELESS_COUNT_OFFSET +
                                                                        COMPLETED_OFFSET);
            if (total >= sent) panel->remaining = total - sent;
        }
    }
    return 1;
}
#endif

static int network_panel(enum Focalized_StockPage page, struct Focalized_NetworkPanel *panel)
{
    if (panel->kind == FOCALIZED_NETWORK_INSTAX) {
        static const enum Focalized_NetworkPage pages[] = {
            FOCALIZED_NETWORK_INSTAX_CONNECT, FOCALIZED_NETWORK_INSTAX_SELECT,
            FOCALIZED_NETWORK_INSTAX_SEND, FOCALIZED_NETWORK_INSTAX_END,
            FOCALIZED_NETWORK_INSTAX_CANCEL, FOCALIZED_NETWORK_INSTAX_ERROR,
        };
        if (page < FOCALIZED_STOCK_PAGE_INSTAX_CONNECT || page > FOCALIZED_STOCK_PAGE_INSTAX_ERROR)
            return 0;
        panel->page = pages[page - FOCALIZED_STOCK_PAGE_INSTAX_CONNECT];
        if (panel->page == FOCALIZED_NETWORK_INSTAX_CONNECT) {
            memcpy(panel->detail, "instax-", 7);
            ui_backup_get_setting_text_forward(FOCALIZED_SETP_INSTAX_SSID, panel->detail + 7, 8, 0);
        }
        return 1;
    }
    if (panel->kind != FOCALIZED_NETWORK_WIRELESS) return pc_network_panel(page, panel);
    switch (page) {
    case FOCALIZED_STOCK_PAGE_WIRELESS_CONNECT: {
        int saved = ui_setting_get_current_profile_value_forward(FOCALIZED_SETP_SMARTPHONE_CONNECTED, 0) == 1;
        char *camera_name = saved ? panel->camera_name : panel->detail;
        panel->page = saved ? FOCALIZED_NETWORK_SAVED_PHONE : FOCALIZED_NETWORK_PHONE;
        if (saved)
            ui_backup_get_setting_text_forward(FOCALIZED_SETP_SMARTPHONE_ID,
                                               panel->detail, sizeof(panel->detail) - 1, 0);
        network_camera_name(camera_name, sizeof(panel->camera_name));
        return 1;
    }
    case FOCALIZED_STOCK_PAGE_WIRELESS_TIMEOUT:
        panel->page = FOCALIZED_NETWORK_TIMEOUT;
        return 1;
    case FOCALIZED_STOCK_PAGE_WIRELESS_HELP:
        panel->page = FOCALIZED_NETWORK_HELP;
        return 1;
#ifdef FOCALIZED_WIRELESS_PEER_POINTER
    case FOCALIZED_STOCK_PAGE_WIRELESS_CONFIRM: {
        const volatile char *caption = *(const volatile char *volatile *)FOCALIZED_WIRELESS_PEER_POINTER;
        panel->page = FOCALIZED_NETWORK_CONFIRM_PHONE;
        if (caption) network_copy_text(panel->detail, caption + 4);
        network_camera_name(panel->camera_name, sizeof(panel->camera_name));
        return 1;
    }
#endif
    case FOCALIZED_STOCK_PAGE_WIRELESS_LOST:
        panel->page = FOCALIZED_NETWORK_LOST;
        return 1;
    case FOCALIZED_STOCK_PAGE_WIRELESS_DISCONNECTED:
        panel->page = FOCALIZED_NETWORK_DISCONNECTED;
        return 1;
    default:
#ifdef FOCALIZED_WIRELESS_CONFIRM_OFFSET
        return wireless_transfer_panel(page, panel);
#else
        return 0;
#endif
    }
}

static void network_finish(void)
{
    WRITE(network_operation.opening, FOCALIZED_DIRECT_OPENING_NONE);
    if (Focalized_networkEditing(network_operation.panel.page)) FM_TextEntry_cancel();
    Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
}

void Focalized_networkOperationTick(void)
{
    if (!Focalized_networkOperationActive()) return;
    if (!Focalized_sessionAppOpen()) {
        WRITE(network_operation.opening, FOCALIZED_DIRECT_OPENING_NONE);
        return;
    }
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    int settled = state.screen == FOCALIZED_STOCK_SHOOTING || state.screen == FOCALIZED_STOCK_PLAYBACK;
    int expired = (int)(FM_FocalHost_timestampMs() - network_operation.deadline) >= 0;
    if (!READ(network_operation.started)) {
        int ready = Focalized_directPcSetup(network_operation.opening) ?
            Focalized_stockSetupReady() : settled;
        if (network_operation.shortcut)
            ready = ready && Focalized_SessionState() == FOCALIZED_SESSION_OPEN &&
                FM_FocalHost_presentedSince(network_operation.launch_revision);
        int result = FOCALIZED_DIRECT_REFUSED;
        if (ready && !FM_FocalHost_keysHeld()) {
#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
            if (network_operation.shortcut && network_operation.panel.kind == FOCALIZED_NETWORK_PC_BACKUP) {
                focalized_exwifi_init_stock(EXWIFI_PC_BACKUP);
                result = FOCALIZED_DIRECT_DONE;
            } else
#endif
                result = Focalized_directOpen(network_operation.opening);
        }
        if (result == FOCALIZED_DIRECT_DONE) {
            WRITE(network_operation.started, 1);
            network_operation.deadline = FM_FocalHost_timestampMs() + 8000u;
        } else if (expired || result == FOCALIZED_DIRECT_DECLINED) {
            if (network_operation.shortcut) network_finish();
            else {
                WRITE(network_operation.opening, FOCALIZED_DIRECT_OPENING_NONE);
                /* Discard the retained starting panel when Fuji declines. */
                Focalized_MenuStack_changed();
            }
            return;
        }
    } else if (state.page >= FOCALIZED_STOCK_PAGE_WIRELESS_CONNECT &&
               state.page <= FOCALIZED_STOCK_PAGE_NETWORK_FOLLOWUP) {
        struct Focalized_NetworkPanel panel = {.parent = network_operation.panel.parent,
                                              .kind = network_operation.panel.kind};
        if (!network_panel(state.page, &panel)) {
            network_finish();
            return;
        }
        network_operation.entered = 1;
        if (panel.page != network_operation.panel.page ||
            panel.error != network_operation.panel.error ||
            panel.wireless_function != network_operation.panel.wireless_function ||
            panel.wireless_error != network_operation.panel.wireless_error ||
            panel.transfer_accepted != network_operation.panel.transfer_accepted ||
            panel.remaining != network_operation.panel.remaining ||
            panel.more_destinations != network_operation.panel.more_destinations ||
            panel.destination_count != network_operation.panel.destination_count ||
            panel.destination_index != network_operation.panel.destination_index ||
            panel.scanning != network_operation.panel.scanning ||
            memcmp(panel.destinations, network_operation.panel.destinations, sizeof(panel.destinations)) ||
            strcmp(panel.detail, network_operation.panel.detail) ||
            strcmp(panel.camera_name, network_operation.panel.camera_name) ||
            strcmp(panel.router_name, network_operation.panel.router_name) ||
            strcmp(panel.progress, network_operation.panel.progress)) {
            enum Focalized_NetworkPage previous = network_operation.panel.page;
            network_operation.panel = panel;
            if (previous != panel.page) {
                if (Focalized_networkEditing(previous)) FM_TextEntry_cancel();
                if (Focalized_networkEditing(panel.page) && !network_text_open(panel.page)) {
                    network_finish();
                    return;
                }
            }
            FM_FocalHost_changed();
        }
        return;
    } else if ((network_operation.entered && settled) || (!network_operation.entered && expired)) {
        network_finish();
        return;
    } else if (network_operation.entered) {
        /* Native radio teardown can blank the scene before restoring the display. */
        return;
    }
    (void)follow_wait();
}
#else
static int select_wireless_operation(int *mode) { (void)mode; return 0; }
#endif

/* A cable from a computer: stock leaves live view, and waits for the display
 * an open app holds there. The app closes once stock has taken the change. */
static int select_usb_operation(int operation)
{
    struct Focalized_StockState state;
    const int next = FM_STOCK(ui_select_next_operation_state)(operation);
    Focalized_stockClassify(&state);
    if (state.usb && Focalized_SessionState() != FOCALIZED_SESSION_CLOSED) Focalized_sessionRequestClose(1);
    return next;
}

/* Fuji's Fn dispatchers, after their assignment and availability checks, and
 * the USB cable all ask here for the next mode. */
static int select_operation_for_session(int operation)
{
    enum { WIRELESS_OPERATION = 8, USB_OPERATION = 11 };
    int mode;
    if (operation == USB_OPERATION) return select_usb_operation(operation);
    if (operation == WIRELESS_OPERATION && select_wireless_operation(&mode)) return mode;
    return FM_STOCK(ui_select_next_operation_state)(operation);
}
FM_HOOK_ENTRY(ui_select_next_operation_state, select_operation_for_session);

#ifdef FOCALIZED_CUSTOM_WB_SUBSTATE
enum { CWB_OPEN_LIMIT_MS = 3000 };
enum custom_wb_phase {
    CWB_IDLE,
    CWB_PREPARE,
    CWB_OPEN,
    CWB_ACTIVE,
    CWB_ACCEPT,
    CWB_RETRY,
    CWB_REOPEN,
    CWB_CLOSE,
    CWB_RETURN,
};

static X70_SHARED struct {
    enum custom_wb_phase phase;
    enum Focalized_CustomWbView view;
    enum Focalized_CustomWbView warning;
    unsigned int key, deadline;
} custom_wb;

extern void ui_machine_22_action_6_helper_0(int request, int value);
extern void ui_machine_12_action_2_helper_0(int request);

/* The native warning opens a menu and snapshots its cursor. Direct WB
 * has no cursor to snapshot, so present that warning in the picker. */
static void custom_wb_exposure_notice(int request)
{
    if (READ(custom_wb.phase) != CWB_ACTIVE) {
        ui_machine_12_action_2_helper_0(request);
        return;
    }
    WRITE(custom_wb.warning, request == 0x1f ? FOCALIZED_CWB_OVER : FOCALIZED_CWB_UNDER);
    FM_FocalHost_schedule();
}
FM_HOOK_CALL(ui_machine_22_action_6_helper_0, ui_machine_12_action_2_helper_0, 1,
              custom_wb_exposure_notice);
FM_HOOK_CALL(ui_machine_22_action_6_helper_0, ui_machine_12_action_2_helper_0, 2,
              custom_wb_exposure_notice);

enum Focalized_CustomWbView Focalized_customWbView(void)
{
    return READ(custom_wb.view);
}

static void custom_wb_show(enum Focalized_CustomWbView view)
{
    if (Focalized_customWbView() == view) return;
    WRITE(custom_wb.view, view);
    FM_FocalHost_changed();
}

static void custom_wb_go(enum custom_wb_phase phase)
{
    WRITE(custom_wb.phase, phase);
    if (phase != CWB_ACTIVE) {
        WRITE(custom_wb.warning, FOCALIZED_CWB_NONE);
        custom_wb_show(phase == CWB_IDLE ? FOCALIZED_CWB_NONE : FOCALIZED_CWB_WAIT);
    }
    FM_FocalHost_schedule();
}

int Focalized_customWbBegin(unsigned int key)
{
    if (!Focalized_sessionAppOpen() || custom_wb.phase != CWB_IDLE) return 0;
    custom_wb.key = key;
    custom_wb.deadline = FM_FocalHost_timestampMs() + CWB_OPEN_LIMIT_MS;
    custom_wb_go(CWB_PREPARE);
    return 1;
}

void Focalized_customWbAnswer(int accept)
{
    if (!accept && (custom_wb.phase == CWB_PREPARE || custom_wb.phase == CWB_OPEN)) {
        custom_wb_go(CWB_IDLE);
        return;
    }
    if (custom_wb.phase != CWB_ACTIVE) return;
    const enum Focalized_CustomWbView view = Focalized_customWbView();
    if (view == FOCALIZED_CWB_RESULT)
        custom_wb_go(accept ? CWB_ACCEPT : CWB_RETRY);
    else if (Focalized_customWbExposureWarning(view))
        custom_wb_go(accept ? CWB_REOPEN : CWB_CLOSE);
    else if (!accept)
        custom_wb_go(CWB_CLOSE);
}

void Focalized_customWbTick(void)
{
    if (custom_wb.phase == CWB_IDLE) return;
    if (!Focalized_sessionAppOpen() && custom_wb.phase != CWB_CLOSE &&
        custom_wb.phase != CWB_RETURN) {
        if (custom_wb.phase == CWB_PREPARE || custom_wb.phase == CWB_OPEN) {
            custom_wb_go(CWB_IDLE);
            return;
        }
        custom_wb_go(CWB_CLOSE);
    }
    switch (custom_wb.phase) {
    case CWB_PREPARE:
        if (FM_FocalHost_keysHeld() || following() || x70_menu_closing()) break;
        /* Visiting SET-UP can leave a native shooting menu behind the
         * picker. Retire it before switching the controller to measurement. */
        if (!stock_screen_session) {
            if (Focalized_stockMenuOpen()) {
                if (Focalized_sessionStockClose() == FOCALIZED_STOCK_FAILED)
                    custom_wb_go(CWB_IDLE);
                break;
            }
            if (!Focalized_sessionStockSettledOnOwnScreen()) break;
            stock_screen_session = 1;
        }
        if (Focalized_directLiveApply(Focalized_whiteBalanceSettings_x70_110[FOCALIZED_WB_SETTING],
                                      custom_wb.key) == FOCALIZED_DIRECT_DONE)
            custom_wb_go(CWB_OPEN);
        break;
    case CWB_OPEN:
        if (Focalized_directCustomWbOpen() == FOCALIZED_DIRECT_DONE)
            custom_wb_go(CWB_ACTIVE);
        break;
    case CWB_ACTIVE: {
        struct Focalized_StockState state;
        Focalized_stockClassify(&state);
        const enum Focalized_CustomWbView warning = READ(custom_wb.warning);
        if (warning != FOCALIZED_CWB_NONE)
            custom_wb_show(warning);
        else if (state.page == FOCALIZED_STOCK_PAGE_CUSTOM_WB_RESULT)
            custom_wb_show(FOCALIZED_CWB_RESULT);
        else if (state.page == FOCALIZED_STOCK_PAGE_CUSTOM_WB)
            custom_wb_show(FOCALIZED_CWB_MEASURE);
        return;
    }
    case CWB_ACCEPT:
    case CWB_RETRY:
        if (Focalized_directCustomWbAnswer(custom_wb.phase == CWB_ACCEPT) == FOCALIZED_DIRECT_DONE)
            custom_wb_go(custom_wb.phase == CWB_ACCEPT ? CWB_CLOSE : CWB_REOPEN);
        break;
    case CWB_REOPEN:
        if (Focalized_directCustomWbClose() == FOCALIZED_DIRECT_DONE) {
            custom_wb.deadline = FM_FocalHost_timestampMs() + CWB_OPEN_LIMIT_MS;
            custom_wb_go(CWB_OPEN);
        }
        break;
    case CWB_CLOSE:
        if (Focalized_directCustomWbClose() == FOCALIZED_DIRECT_DONE)
            custom_wb_go(CWB_RETURN);
        break;
    case CWB_RETURN:
        if (Focalized_sessionStockSettledOnOwnScreen()) {
            custom_wb_go(CWB_IDLE);
            return;
        }
        break;
    case CWB_IDLE:
        return;
    }
    if ((custom_wb.phase == CWB_PREPARE || custom_wb.phase == CWB_OPEN) &&
        (int)(FM_FocalHost_timestampMs() - custom_wb.deadline) >= 0) {
        custom_wb_go(CWB_IDLE);
        return;
    }
    (void)follow_wait();
}
#endif

enum Focalized_StockStatus Focalized_sessionStockReconcile(void)
{
    struct Focalized_StockState state;
    int result;
    enum stock_flow flow = READ(Focalized_stockRun.phase);
    Focalized_stockClassify(&state);
    if (x70_menu_driver_failed()) return FOCALIZED_STOCK_FAILED;
    if (x70_menu_driver_switching_root()) {
        if (!stock_active_in(state.screen) && !Focalized_stockMenuDepth()) {
            Focalized_sessionStockCancelHandoff();
            return FOCALIZED_STOCK_CLOSED;
        }
        enum Focalized_StockStatus status = stock_root_step();
        if (status == FOCALIZED_STOCK_ROOT_READY) {
            if (!Focalized_stockRun.item) return FOCALIZED_STOCK_FAILED;
            return Focalized_sessionStockBeginHandoff();
        }
        return status;
    }
    switch (flow) {
    case STOCK_OPENING:
        return Focalized_stockOpeningStep();
    case STOCK_MENU_OPENING:
        return menu_opened_step(&state);
    case STOCK_POSITIONING:
        result = select_handoff();
        if (result < 0) return FOCALIZED_STOCK_FAILED;
        return result ? FOCALIZED_STOCK_WAITING : activate_handoff();
    case STOCK_PRESSING:
        result = x70_menu_driver_pressed();
        if (result == X70_MENU_DRIVER_WAITING) return FOCALIZED_STOCK_WAITING;
        if (result == X70_MENU_DRIVER_FAILED) return FOCALIZED_STOCK_FAILED;
        break;
    case STOCK_SHOWN:
        break;
    case STOCK_IDLE:
        return FOCALIZED_STOCK_WAITING;
    default:
        return FOCALIZED_STOCK_FAILED;
    }
    /* SCREEN SET-UP's LCD adjustment passes through a mode change and
     * returns to SCREEN SET-UP. */
    if (state.screen == FOCALIZED_STOCK_MODE_CHANGING ||
        Focalized_stockAdjustingLcd(&state))
        return FOCALIZED_STOCK_WAITING;
    if (!stock_active_in(state.screen)) return FOCALIZED_STOCK_CLOSED;
    if (stock_returned(&state)) return FOCALIZED_STOCK_RESUME;
    stock_go(STOCK_SHOWN);
    return FOCALIZED_STOCK_WAITING;
}

unsigned int Focalized_sessionPlatformObserverStackBytes(void) { return SCENE_STACK_BYTES; }
static void plan_observer_stack(const struct FM_FocalArenaPlanned *plan)
{
    *plan->observer_stack_bytes = SCENE_STACK_BYTES;
}
FM_ON(FM_FocalArenaPlanned, plan_observer_stack);

/* A hosted page changed outside a key: its owner posts the frame step. */
static void presentation_changed(void)
{
    if (Focalized_SessionState() != FOCALIZED_SESSION_OPEN || Focalized_sessionDecidingKey()) return;
    if (x70_menu_closing() && !Focalized_sessionNativePlaybackHeld() && !Focalized_customWbActive())
        Focalized_sessionFollowStockClose();
    else FM_FocalHost_schedule();
}

/* A row's x70_menu_close while the menu shows over live view, where stock's
 * menu is not open: the session closes itself. */
static int close_over_live_view(void)
{
    if (Focalized_SessionState() == FOCALIZED_SESSION_OPEN) Focalized_sessionRequestClose(0);
    return 0;
}

static int return_from_overlay(void)
{
    if (Focalized_SessionState() != FOCALIZED_SESSION_CLOSED) return 0;
    return Focalized_sessionOpenMenu(FOCALIZED_INPUT_KEY_OK, FM_INPUT_KEY_PRESS);
}

int Focalized_sessionPlatformDriverKey(unsigned int key, int release)
{
    return x70_menu_driver_claim_key(key, release);
}

int Focalized_sessionPlatformStockMenuClosing(void) { return x70_menu_closing(); }

void Focalized_sessionPlatformWithholdStockMarks(int withheld)
{
    x70_compositor_withhold_stock_marks(X70_STOCK_MARKS_SESSION, withheld);
}

void Focalized_sessionPlatformWithholdRender(int withheld)
{
    x70_compositor_withhold_render(withheld);
}

int Focalized_sessionPlatformStockRenderSkipped(void) { return FM_OSDCapture_stockRenderSkipped(); }

void Focalized_sessionPlatformMenuSceneReleased(void) { (void)x70_menu_takeover_released(); }

int Focalized_sessionPlatformMatchOutput(void)
{
    return FM_GLDisplay_matchOutput(FM_FocalRenderer_glDisplay());
}

int Focalized_sessionPlatformStockForeground(void) { return FM_ScreenOverlay_foregroundVisible(); }

/* Focal draws the overlay; this only reserves stock's shooting display. */
static void foreground(void) {}

int Focalized_sessionPlatformReserveStockDisplay(int (*hides)(void))
{
    return x70_screen_overlay_register_foreground_feature(foreground, hides, 0);
}

unsigned int Focalized_sessionPlatformStyleWord(void)
{
    return (unsigned int)READ(x70_menu_style_selected);
}

int Focalized_sessionPlatformObserverStack(unsigned char **stack)
{
    if (!FM_FocalArena_part(FM_FOCAL_ARENA_OBSERVER_STACK) && FM_FocalArena_ensureBoot() < 0)
        return FOCALIZED_SESSION_ERROR_STACK_ALLOC;
    /* observe_scene is a UILIB callback, on CPU0 as the UI task is (see
     * host.c): the same cache-ownership rule holds for its stack. */
    *stack = FM_FocalArena_part(FM_FOCAL_ARENA_OBSERVER_STACK);
    return *stack ? 0 : FOCALIZED_SESSION_ERROR_STACK_ALLOC;
}

int Focalized_sessionPlatformObserve(void *stack)
{
    scene_stack = stack;
    x70_menu_driver_set_wake(FM_FocalHost_schedule);
    x70_menu_page_presentation_observer = presentation_changed;
    x70_menu_presenter_close = close_over_live_view;
    if (FM_MenuDialog_setPresenter)
        /* The menu is memoized: only its own change signal reads a dialog that
         * opened with no input, such as a failed save's. */
        FM_MenuDialog_setPresenter(Focalized_sessionMenuOpen, Focalized_MenuStack_changed);
    x70_menu_presenter_return = return_from_overlay;
    x70_menu_presenter_open = Focalized_sessionShown;
    if (x70_screen_overlay_register_feature(observe_scene, 0))
        return FOCALIZED_SESSION_ERROR_OVERLAY_REGISTER;
    if (x70_compositor_observe_commit(observe_stock_commit))
        return FOCALIZED_SESSION_ERROR_COMMIT_REGISTER;
    if (x70_compositor_observe_frame_complete(stock_frame_drawn))
        return FOCALIZED_SESSION_ERROR_FRAME_REGISTER;
    if (x70_menu_takeover_register(Focalized_sessionClaims))
        return FOCALIZED_SESSION_ERROR_MENU_TAKEOVER_REGISTER;
    if (FM_Input_keyFilterRegister(observe_stock_input))
        return FOCALIZED_SESSION_ERROR_KEY_FILTER_REGISTER;
    return 0;
}

/* Four output periods of the camera's 18.3 ms GL output callback. The hold
 * keeps the entry key from showing stock's partial menu before our layer opens. */
#define FOCALIZED_STOCK_OUTPUT_HOLD_MS 80u

void Focalized_sessionPlatformWithholdStockOutput(void)
{
    x70_compositor_hold_stock_output(FOCALIZED_STOCK_OUTPUT_HOLD_MS);
}

/* Stock's shooting display first shows its cross, its focus frame and its
 * icons over about 700 ms (X-E2S emulator, without the SD card's settings
 * copy: 3.29 to 3.93 s); the app's first frame follows at 4.09 s. Live view
 * shows from 3.23 s. Stock's OSD and focus frame stay off the panel, live
 * view on it, until the app's first output. The limit covers the app's
 * first frame from screen-on with margin: X-E2S 1.16 s, X70 1.1 s. */
#define FOCALIZED_BOOT_HOLD_MS 2500u

void Focalized_sessionPlatformBoot(void)
{
    if (x70_screen_overlay_register_feature(observe_overlay_scene, 0)) {
        FM_LOG_TEXT("FUI boot observer refused", 0);
        return;
    }
    boot_hold = 1;
    /* The app's first frame needs no Background work: Background waits for it. */
    FM_Startup_firstFrameExpected();
    x70_compositor_hide_stock_osd(FOCALIZED_BOOT_HOLD_MS);
    FM_LOG_TEXT("FUI boot hold", FOCALIZED_BOOT_HOLD_MS);
}

/* Stock's menu entry (0x01073544) sets the continuous-AF control to its menu
 * value and publishes the record parameters; about 2.3 s later REC selects
 * its reduced live-view processing (emulator: AE/AF metering 54 to 18 per
 * second, all cores 57 to 23 million instructions per second). Stock's menu
 * return sets the shooting value again (0x01078988). */
void ui_apply_caf_menu_state(int setting);
int ui_apply_record_params_after_avout(void);
int ui_record_parameter_has_pending_change(int setting);
#define RECORD_REQUEST_GATE 0x56 /* Any record request in progress. */
static int live_view_reduced, covered_exposure_mode;

/* Stock's menu closes when a dial or ring changes the exposure mode, and
 * stays open for a turn within it (emulator, 2026-11-18: S to P, S to M
 * close it within 50 ms; shutter speed in S and M, aperture in M do not).
 * Over the shooting display the menu does the same once stock has taken the
 * control's notification. */
static void exposure_mode_check(void)
{
    if (live_view_covered && READ(ui_input_settings.record_mode) != covered_exposure_mode)
        Focalized_sessionRequestClose(0);
}

/* The session closed for USB mode, and live view's processing is still to
 * be put back. */
static int live_view_waits(const struct Focalized_StockState *state)
{
    return !live_view_covered && live_view_reduced && state->mode == FOCALIZED_STOCK_MODE_RECORD &&
        state->screen != FOCALIZED_STOCK_MODE_CHANGING;
}

static void settle_live_view(void)
{
    /* Stock's own menu sets its value, and its return the shooting one. */
    if (!live_view_covered && Focalized_sessionStockActive()) {
        live_view_reduced = 0;
        return;
    }
    /* Stock drops the driver's MENU while the record parameters are
     * pending (emulator: published as GL hides, pending for 20 ms): the
     * shooting value waits until stock's menu has opened or the session
     * has closed without it. */
    if (!live_view_covered && READ(Focalized_stockRun.phase) == STOCK_MENU_OPENING) return;
    if (live_view_covered == live_view_reduced) return;
    /* live_view_waits asks for a frame step once stock is back in REC. */
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (!live_view_covered && state.usb) return;
    /* Stock refuses a second request and puts its earlier settings back, the
     * output included. The frame step asks again. */
    if (ui_record_parameter_has_pending_change(RECORD_REQUEST_GATE)) {
        FM_FocalHost_schedule();
        return;
    }
    live_view_reduced = live_view_covered;
    ui_apply_caf_menu_state(live_view_covered ? 0xa6 : 0xa5);
    (void)ui_apply_record_params_after_avout();
}

void Focalized_sessionPlatformCoverLiveView(int covered)
{
    if (covered && !live_view_covered) covered_exposure_mode = READ(ui_input_settings.record_mode);
    live_view_covered = covered;
    if (!covered && Focalized_sessionNativePlaybackHeld()) {
        live_view_reduced = 0;
        return;
    }
    settle_live_view();
}
