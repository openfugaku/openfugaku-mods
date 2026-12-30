/* The menu apps' session and its declaration on each runtime frame step. */
#include "fm_menu.h"
#include "custom_wb.h"
#include "network_operation.h"
#include "focus_area.h"
#include "stock_screen.h"
#include "overlay.h"
#include "session_internal.h"
#include "shooting_layer.h"
#include "session_platform.h"
#include "fm_focal_host.h"
#include "fm_focal_host_touch.h"
#include "focal_ui.h"
#include "menu_rows.h"
#include "MenuStack.h"
#include "menu_observation.h"
#include "raw_conversion.h"
#include "playback_operation.h"
#include "q_menu.h"
#include "fm_log.h"
#include "session_log.h"
#include <string.h>

extern void FM_MenuDialog_cancelPresented(void) __attribute__((weak));
extern void FM_TextEntry_setPresenter(int (*active)(void), void (*redraw)(void)) __attribute__((weak));
extern void FM_TextEntry_cancel(void) __attribute__((weak));
extern void Focalized_assignedFnPickerCancel(void) __attribute__((weak));
extern void Focalized_nativeFnPickerEnd(void) __attribute__((weak));
extern void Focalized_driveShortcutEnd(void) __attribute__((weak));
extern void Focalized_directPlaybackAspectRefresh(void) __attribute__((weak));

X70_SHARED enum Focalized_SessionState Focalized_sessionPhase;
struct Focalized_SessionClose Focalized_sessionClose;
static X70_SHARED volatile unsigned int native_playback_held;

void Focalized_sessionHoldNativePlayback(int held)
{
    WRITE(native_playback_held, held != 0);
    FM_FocalHost_schedule();
}

int Focalized_sessionNativePlaybackHeld(void)
{
    return READ(native_playback_held) != 0 ||
        (Focalized_rawMenuActive && Focalized_rawMenuActive()) ||
        (Focalized_playbackOperationActive && Focalized_playbackOperationActive());
}

/* The stock row the user is at, with its ancestry, as the session's own
 * copy: it outlives the app's records, which are reclaimed as the app
 * closes or hands off, and stock's cursor is put there after the app has
 * gone. app_select alone writes `selected`: from the opening, then from
 * each selection the app tells. `exit_target` is the row an exit hands to
 * stock, a different fact. */
enum { NATIVE_PARENT_CAPACITY = 16 };
struct native_selection {
    struct Focalized_MenuItem item;
    struct Focalized_NativeParent parents[NATIVE_PARENT_CAPACITY];
    unsigned int tab_rail;
    int valid;
};
static struct {
    struct Focalized_RootProps root;
    enum Focalized_AppStatus status;
    struct native_selection selected, exit_target;
    enum Focalized_AppExit exit_reason;
    int exit_pending;
    int side;
} app;

/* Which app the root declares, published for tools and walkthroughs. */
X70_SHARED volatile unsigned int Focalized_sessionAppChoice;

static void copy_selection(struct native_selection *out,
                           const struct Focalized_MenuItem *item,
                           unsigned int tab_rail)
{
    out->valid = item && item->native_parent_count <= NATIVE_PARENT_CAPACITY;
    out->tab_rail = tab_rail;
    if (!out->valid) return;
    Focalized_MenuItem_copy(&out->item, item);
    if (item->native_parent_count)
        memcpy(out->parents, item->native_parents,
               item->native_parent_count * sizeof *out->parents);
    out->item.native_parents = out->parents;
}

static void app_select(const struct Focalized_MenuItem *item, unsigned int tab_rail)
{
    copy_selection(&app.selected, item, tab_rail);
}

const struct Focalized_MenuItem *Focalized_sessionSelection(unsigned int *tab_rail)
{
    *tab_rail = app.selected.tab_rail;
    return app.selected.valid ? &app.selected.item : 0;
}

static void app_set_status(enum Focalized_AppStatus status) { app.status = status; }

enum Focalized_AppStatus Focalized_sessionAppStatus(void) { return app.status; }

static void app_exit(enum Focalized_AppExit reason, const struct Focalized_MenuItem *item)
{
    if (app.exit_pending) return;
    copy_selection(&app.exit_target, item, 0);
    app.exit_reason = reason;
    app.exit_pending = 1;
    FM_FocalHost_schedule();
}

static void app_failed(int error)
{
    session_error = error;
    FM_FocalHost_schedule();
}

const struct Focalized_AppDelegate Focalized_sessionAppDelegate = {
    .status = app_set_status,
    .exit = app_exit,
    .selected = app_select,
    .failed = app_failed,
};

static void set_app(enum Focalized_AppChoice choice)
{
    app.root.app = choice;
    Focalized_MenuObservation_clear();
    WRITE(Focalized_sessionAppChoice, choice);
}

int Focalized_sessionMenuOpen(void)
{
    return app.root.app == FOCALIZED_APP_MENU && Focalized_SessionState() == FOCALIZED_SESSION_OPEN;
}

/* A screen of Focal's (menu or Q) shows or is opening or closing: it owns the keys. */
int Focalized_sessionShown(void) { return Focalized_SessionState() != FOCALIZED_SESSION_CLOSED; }

int Focalized_sessionMounted(void) { return app.root.app != FOCALIZED_APP_NONE; }

/* Stock's MENU opens the menu of the side it is on, REC's or playback's:
 * 1 REC or SET-UP from REC, 2 playback or SET-UP from playback, 0 neither. */
static int stock_side(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    switch (state.mode) {
    case FOCALIZED_STOCK_MODE_RECORD:
    case FOCALIZED_STOCK_MODE_SETUP_RECORD: return 1;
    case FOCALIZED_STOCK_MODE_PLAYBACK:
    case FOCALIZED_STOCK_MODE_SETUP_PLAYBACK: return 2;
    default: return 0;
    }
}

int Focalized_sessionOpenApp(enum Focalized_AppChoice choice, struct Focalized_AppOpening request,
                             enum Focalized_AppStatus initial_status)
{
    if (choice == FOCALIZED_APP_NONE) return FOCALIZED_SESSION_ERROR_PLUGIN_UNAVAILABLE;
    if (choice == FOCALIZED_APP_MENU && request.root == FM_MENU_NONE)
        return FOCALIZED_SESSION_ERROR_VIEW_OPEN;
    app_select(request.selection, request.tab_rail);
    /* The app opens at the place; the selection is the session's. */
    request.selection = 0;
    app.root.open = request;
    ++app.root.opening;
    app.status = initial_status;
    app.exit_pending = 0;
    app.side = stock_side();
    set_app(choice);
    /* A warm menu can be mounted while stock owns the keys. Let the
     * session's open state decide when an editor may take input. */
    if (choice == FOCALIZED_APP_MENU && FM_TextEntry_setPresenter)
        FM_TextEntry_setPresenter(Focalized_sessionMenuOpen, Focalized_sessionRedraw);
    FM_FocalHost_resetMotion();
    FM_FocalHost_changed();
    return 0;
}

static void unmount(void)
{
    if (app.root.app == FOCALIZED_APP_MENU) {
        if (Focalized_assignedFnPickerCancel) Focalized_assignedFnPickerCancel();
        if (Focalized_nativeFnPickerEnd) Focalized_nativeFnPickerEnd();
        if (Focalized_driveShortcutEnd) Focalized_driveShortcutEnd();
        if (FM_TextEntry_cancel) FM_TextEntry_cancel();
        if (FM_MenuDialog_cancelPresented) FM_MenuDialog_cancelPresented();
    }
    set_app(FOCALIZED_APP_NONE);
    app.status = FOCALIZED_APP_OPEN;
    app.exit_pending = 0;
}

/* The main menu closed on its root page, with no options or sheet over it, to
 * the shooting display on the side of stock it opened on: it stays mounted
 * where it closed, and MENU shows it there without laying it all out again.
 * Standalone shortcuts have their own root and are discarded on close.
 * A close to one of stock's screens (an editor, Q) or one that completes
 * after stock changed sides (a half-press leaving playback) unmounts it. A
 * kept menu gives way when stock claims a page (Q), and stays through
 * stock's other screens (a half-press leaves the shooting display: mounting
 * it again costs 540-600 ms on the X-E2S each time). */
static int closed_menu_stays(void)
{
    return app.root.app == FOCALIZED_APP_MENU && app.root.open.root == FM_Menu_getRootId() &&
        Focalized_fujimodStyle() &&
        !FM_FocalHost_failed() && Focalized_MenuStack_depth() == 1 &&
        app.side && app.side == stock_side() &&
        Focalized_sessionStockFocus() == FOCALIZED_INPUT_SHOOTING;
}

static int warm_stale(void)
{
    return READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSED &&
        Focalized_sessionMounted() && (!Focalized_sessionWarmStays() ||
        Focalized_sessionStockFocus() == FOCALIZED_INPUT_TAB_RAIL ||
        Focalized_sessionStockFocus() == FOCALIZED_INPUT_MENU_CONTENT);
}

/* Each frame stock shows, on its display task. Only the UI task unmounts:
 * MENU mounts the app there before the session leaves CLOSED, and an app
 * unmounted in between opens a menu that takes no keys. */
void Focalized_sessionObserveWarm(void)
{
    if (warm_stale()) FM_FocalHost_schedule();
}

void Focalized_sessionRetireWarm(void)
{
    if (!warm_stale()) return;
    unmount();
    FM_FocalHost_changed();
}

static void declare(const void *props)
{
    struct Focalized_RootProps root = *(const struct Focalized_RootProps *)props;
    const enum Focalized_SessionState phase = Focalized_SessionState();
    root.shown = phase != FOCALIZED_SESSION_CLOSED;
    /* Playback opens the network panel over the root without pushing a
     * submenu. Its stock scene and selection can change at depth one. */
    root.reads_stock = root.shown &&
        (root.app == FOCALIZED_APP_Q || Focalized_MenuStack_depth() > 1 ||
         Focalized_networkOperationActive() || phase == FOCALIZED_SESSION_CLOSING);
    Focalized_Root(root);
}

void Focalized_sessionComponent(Focal_LayerComponent *component, const void **props,
                                unsigned int *revision)
{
    *component = (Focalized_sessionMounted() || Focalized_shootingLayerShown()) ? declare : 0;
    *props = &app.root;
    if (revision) *revision = app.root.opening;
}

static unsigned int opening_deadline_ms;

unsigned int Focalized_handoverIllegalCount;
X70_SHARED volatile unsigned int Focalized_handoverStatus;
static X70_SHARED enum Focalized_HandoverCause last_cause = FOCALIZED_HANDOVER_RELEASED;

/* Host builds stop at an illegal handover; a host check that drives one on
 * purpose builds with FOCALIZED_HANDOVER_ASSERT 0 and reads the count. A
 * camera build never stops there: the ARM32 bodies, and the AArch64 bodies,
 * whose build is freestanding and has no assert.h. */
#ifndef FOCALIZED_HANDOVER_ASSERT
#if defined(__arm__) || !__STDC_HOSTED__
#define FOCALIZED_HANDOVER_ASSERT 0
#else
#define FOCALIZED_HANDOVER_ASSERT 1
#endif
#endif
#if FOCALIZED_HANDOVER_ASSERT
#include <assert.h>
#endif

static struct Focalized_HandoverFacts handover_facts(enum Focalized_SessionState phase)
{
    struct Focalized_HandoverFacts facts = {0};
    if (phase == FOCALIZED_SESSION_OPENING) facts.key_entry = Focalized_sessionMenuEntry() != 0;
    if (phase == FOCALIZED_SESSION_CLOSING)
        facts.frame_retained = Focalized_sessionClose.frame == FOCALIZED_CLOSE_RETAIN_FRAME;
    if (phase == FOCALIZED_SESSION_HANDING_OFF || phase == FOCALIZED_SESSION_RETURNING) {
        struct Focalized_StockState state;
        Focalized_stockClassify(&state);
        facts.stock_menu_beneath =
            state.screen == FOCALIZED_STOCK_Q || state.screen == FOCALIZED_STOCK_MENU;
    }
    return facts;
}

/* The owners of the screen, the input and the display now. */
static struct Focalized_Owners owners_now(void)
{
    const enum Focalized_SessionState phase = READ(Focalized_sessionPhase);
    return Focalized_handoverOwners(phase, handover_facts(phase));
}

static void publish_handover(void)
{
    const enum Focalized_SessionState phase = READ(Focalized_sessionPhase);
    WRITE(Focalized_handoverStatus,
          Focalized_handoverStatusWord(phase, last_cause, owners_now()));
}

/* A cause the machine does not allow in this phase: the phase stays, and the
 * runtime fails at the next frame step, so recovery hands everything back to
 * stock through CLOSING. */
static void handover_illegal(enum Focalized_SessionState from, enum Focalized_HandoverCause cause)
{
    (void)from;
    (void)cause;
    ++Focalized_handoverIllegalCount;
    FM_LOG_TEXT("FUI handover illegal", (unsigned int)from | (unsigned int)cause << 8);
#if FOCALIZED_HANDOVER_ASSERT
    assert(!"illegal Focal handover");
#endif
    if (!session_error) session_error = FOCALIZED_SESSION_ERROR_HANDOVER;
    FM_FocalHost_schedule();
}

/* The only writer of Focalized_sessionPhase: the machine's next phase for
 * `cause`, then that phase's entry work. */
void Focalized_sessionGo(enum Focalized_HandoverCause cause)
{
    const enum Focalized_SessionState from = READ(Focalized_sessionPhase);
    const int to = Focalized_handoverNext(from, cause);
    if (to == FOCALIZED_HANDOVER_ILLEGAL) {
        handover_illegal(from, cause);
        return;
    }
    if (to == FOCALIZED_HANDOVER_STAY) {
        FM_LOG_TEXT("FUI phase stays", (unsigned int)from | (unsigned int)cause << 8);
        FM_FocalHost_schedule();
        return;
    }
    const enum Focalized_SessionState next = (enum Focalized_SessionState)to;
    last_cause = cause;
    Focalized_logPhase((unsigned int)from, (unsigned int)next, (unsigned int)cause);
    /* A session's close is its own: it starts undecided as the session
     * opens, and none is left once it has closed. A close left over would
     * keep stock's menu open, or not close it. */
    if (next == FOCALIZED_SESSION_CLOSED || next == FOCALIZED_SESSION_OPENING)
        Focalized_sessionClose = (struct Focalized_SessionClose){
            .stock = FOCALIZED_CLOSE_STOCK, .frame = FOCALIZED_CLOSE_RELEASE_FRAME};
    if (next != FOCALIZED_SESSION_OPEN) WRITE(Focalized_sessionPhase, next);
    switch (next) {
    case FOCALIZED_SESSION_CLOSED:
        /* Q can own the native settings transaction before its app mounts. */
        Focalized_qSessionEnd(0);
        Focalized_sessionStockCancelHandoff();
        Focalized_sessionEntryClear();
        if (FM_FocalHost_failed()) Focalized_sessionDropKeptMenu();
        Focalized_sessionStockSaveSelection();
        stock_screen_session = 0;
        WRITE(native_playback_held, 0);
        /* A display that failed under the open session gave stock its
         * redraw while the session still drew stock's menu scene: stock
         * rendered the menu empty, and an idle menu draws nothing more. */
        Focalized_sessionPlatformMenuSceneReleased();
        if (closed_menu_stays()) FM_FocalHost_warmAdopt();
        else unmount();
        FM_FocalHost_changed();
        if (Focalized_directPlaybackAspectRefresh) Focalized_directPlaybackAspectRefresh();
        break;
    case FOCALIZED_SESSION_OPENING:
        Focalized_sessionDropKeptMenu();
        opening_deadline_ms = FM_FocalHost_timestampMs() + FOCALIZED_OPEN_LIMIT_MS;
        /* Without a delayed wake the opening's own steps (GL, stock) check
         * the deadline below. */
        if (FM_FocalHost_wakeAfter(FOCALIZED_OPEN_LIMIT_MS) < 0) {}
        break;
    case FOCALIZED_SESSION_RETURNING:
        break;
    case FOCALIZED_SESSION_OPEN:
        Focalized_sessionEntryClear();
        /* The frame showing the app is requested before OPEN is published,
         * so a reader that sees OPEN also sees the host's layout pending
         * until it has laid out the app's screen. */
        FM_FocalHost_redraw();
        WRITE(Focalized_sessionPhase, next);
        break;
    case FOCALIZED_SESSION_HANDING_OFF:
        FM_FocalHost_touchClose();
        /* An app that closed for a requested opening keeps its last frame
         * until stock's screen shows; its pages end before stock's menu
         * closes, as on any close. */
        if (Focalized_sessionClose.frame == FOCALIZED_CLOSE_RETAIN_FRAME) unmount();
        else FM_FocalHost_release();
        break;
    case FOCALIZED_SESSION_CLOSING:
        /* A close while closing runs the entry work again for what it now
         * decides (its frame, stock's side), but keeps the first deadline:
         * closes that keep coming cannot hold CLOSING open. */
        if (from != FOCALIZED_SESSION_CLOSING)
            Focalized_sessionCloseStart(FM_FocalHost_timestampMs());
        FM_FocalHost_touchClose();
        if (Focalized_rawMenuActive && Focalized_rawMenuActive()) Focalized_rawMenuAbandon();
        if (FM_FocalHost_failed()) Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
        else if (Focalized_customWbActive()) Focalized_sessionClose.frame = FOCALIZED_CLOSE_RETAIN_FRAME;
        if (Focalized_sessionClose.frame == FOCALIZED_CLOSE_RELEASE_FRAME) {
            struct Focalized_StockState stock;
            Focalized_stockClassify(&stock);
            if (FM_FocalHost_failed() || !Focalized_shootingLayerShown() ||
                stock.screen != FOCALIZED_STOCK_SHOOTING)
                FM_FocalHost_release();
        }
        if (!closed_menu_stays()) unmount();
        FM_FocalHost_closing();
        break;
    case FOCALIZED_SESSION_PHASES:
        break;
    }
    publish_handover();
    FM_FocalHost_schedule();
}

enum FM_FocalStep Focalized_sessionStep(void)
{
    if (Focalized_customWbTick) Focalized_customWbTick();
    if (Focalized_networkOperationTick) Focalized_networkOperationTick();
    if (Focalized_focusAreaTick) Focalized_focusAreaTick();
    if (Focalized_rawMenuTick) Focalized_rawMenuTick();
    if (Focalized_playbackOperationTick) Focalized_playbackOperationTick();
    if (Focalized_sessionAppOpen() && app.exit_pending &&
        (app.exit_reason != FOCALIZED_APP_EXIT_HANDOFF ||
         READ(Focalized_sessionPhase) != FOCALIZED_SESSION_OPENING)) {
        app.exit_pending = 0;
        Focalized_sessionAppExited(app.exit_reason, app.exit_target.valid ? &app.exit_target.item : 0);
    }
    Focalized_sessionInputDrain();
    if (session_error < 0 && !FM_FocalHost_failed()) FM_FocalHost_fail(session_error);
    /* An explicit menu route is an event of CLOSED and OPEN, which take it
     * in place of their step; the other phases settle first. */
    if (Focalized_openMenuEvent(READ(Focalized_sessionPhase))) return FM_FOCAL_IDLE;
    switch (READ(Focalized_sessionPhase)) {
    case FOCALIZED_SESSION_CLOSED:
        Focalized_sessionClosedStep();
        break;
    case FOCALIZED_SESSION_OPENING: {
        /* An opening that waits on GL or stock forever fails loudly. The
         * wake stays armed for the limit, as another wake may replace it. */
        const int left = (int)(opening_deadline_ms - FM_FocalHost_timestampMs());
        if (left <= 0) {
            if (!FM_FocalHost_failed()) FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_OPEN_TIMEOUT);
            return FM_FOCAL_IDLE;
        }
        if (FM_FocalHost_wakeAfter((unsigned int)left) < 0) {}
        return Focalized_sessionOpeningStep();
    }
    case FOCALIZED_SESSION_OPEN:
        return Focalized_sessionPrepareFrame();
    case FOCALIZED_SESSION_HANDING_OFF:
        Focalized_sessionHandoffStep();
        break;
    case FOCALIZED_SESSION_RETURNING:
        Focalized_sessionReturnStep();
        break;
    case FOCALIZED_SESSION_CLOSING:
        Focalized_sessionCloseStep();
        break;
    case FOCALIZED_SESSION_PHASES:
        break;
    }
    return FM_FOCAL_IDLE;
}

enum Focalized_SessionState Focalized_SessionState(void) { return READ(Focalized_sessionPhase); }

/* The machine's input owner: open, or opening after a key. */
int Focalized_sessionAppOpen(void)
{
    return owners_now().input == FOCALIZED_OWNER_FOCAL;
}

/* The machine's display owner: stock's menu scenes stay Focal's while it is. */
int Focalized_sessionClaims(unsigned int scene)
{
    return !FM_FocalHost_failed() && !FM_FocalHost_tearingDown() &&
        owners_now().display == FOCALIZED_OWNER_FOCAL && Focalized_sessionStockClaims(scene);
}
