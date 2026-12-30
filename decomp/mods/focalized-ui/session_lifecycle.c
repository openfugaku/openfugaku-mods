/* Register session storage and open the root's app: OPENING's work. */
#include "fm_menu.h"
#include "stock_screen.h"
#include "shooting_layer.h"
#include "custom_wb.h"
#include "session_internal.h"
#include "fm_focal_host_frame.h"
#include "fm_focal_host_touch.h"
#include "fm_focal_host_display.h"
#include "session_platform.h"
#include "direct_actions.h"
#include "raw_conversion.h"
#include "q_menu.h"
#include "shooting_shortcuts.h"
#ifndef FOCALIZED_STOCK_FACTS_ABSENT
#include "target_facts.generated.h"
#endif
#include "focalized_log.h"
#ifdef X70MOD_DEBUG
#include "telemetry.h"
#endif
#include "fm_log.h"
#include <string.h>

/* The session's registration. Registration runs during late init, before
 * overlay48 -- which the classifier reads stock's scene through -- is
 * resident, so a registration over an open stock menu (a reinstall) leaves
 * its takeover to the first frame step. */
enum {
    /* The mod has not registered the session. */
    REGISTRATION_NONE,
    /* Registered, with the reinstall takeover still to run. */
    REGISTRATION_TAKEOVER_PENDING,
    /* Registered, with the takeover run or not needed. */
    REGISTRATION_SETTLED,
};
int session_error;

static struct entry_run {
    int registration;
    /* Where the mounted menu was opened: stock's root and its place in the
     * menu tree; no root while MENU's warm mount is still to be made. */
    struct {
        const struct x70_menu_node *root;
        struct Focalized_AppOpening place;
    } model;
    /* What OPENING opens from: MENU's key and the input revision it
     * showed, or stock's own context with the selection to restore. */
    struct {
        const struct Focalized_MenuItem *selection;
        /* Stock's place before its cursor was restored to the neutral row. */
        struct Focalized_AppOpening place;
        unsigned int tab_rail;
        unsigned int key, revision;
        /* MENU over stock's open menu that the menu took itself; over
         * stock's own screen (stock_screen_session) the menu always does. */
        unsigned char over_menu, phase;
        unsigned char prepared, place_valid;
        /* Zero, FOCALIZED_Q_DEFERRED or FOCALIZED_Q_OPENED. */
        unsigned char quick_menu;
        FM_MenuId raw_row;
    } request;
} entry = {.request = {.raw_row = FM_MENU_NONE}};

/* The menu took the entry key: stock stays where it is. */
static int entry_taken(void)
{
    return stock_screen_session || entry.request.over_menu;
}

/* The same page and row of the menu tree. */
static int same_place(const struct Focalized_AppOpening *a, const struct Focalized_AppOpening *b)
{
    return a->root == b->root && a->depth == b->depth && a->row == b->row &&
        a->option == b->option && a->tab_rail == b->tab_rail &&
        (!a->depth || a->path[a->depth - 1] == b->path[b->depth - 1]);
}

static int open_view(struct Focalized_AppOpening place,
                      const struct Focalized_MenuItem *selection, unsigned int tab_rail)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    int native_q = state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q;
    /* Over stock's Q with no menu page of its own, the Q app follows stock. */
    int follow_native = native_q && place.root == FM_MENU_NONE;
    place.selection = selection;
    place.tab_rail = tab_rail;
    int result = Focalized_sessionOpenApp(follow_native ?
        FOCALIZED_APP_Q : Focalized_styleApp(), place,
        follow_native ? FOCALIZED_APP_WAIT : FOCALIZED_APP_OPEN);
    if (result) return result;
    /* Over stock's Q the app stands on stock's controller, which owns its exit. */
    Focalized_sessionClose.stock = native_q ? FOCALIZED_CLOSE_LEAVE_STOCK : FOCALIZED_CLOSE_STOCK;
    return 0;
}

/* ---- The warm menu ------------------------------------------------------ */

/* A close leaves the menu's last frame on the panel until the next owner's
 * first frame: stock's, or the shooting layer's when Focal keeps the display.
 * A stock screen presented before the session reaches CLOSED (RESIZE OK?,
 * which stock does not draw again) already replaced it.
 * Until then the menu owns BACK (runtime_app.c) and the hidden menu does not
 * mount, since its mount and
 * first layout run on stock's UI task and held that redraw back by about
 * 430 ms (X-E2S: BACK to stock's display 782 ms, 350 ms without). The mount
 * waits at most WARM_WAIT_MS. */
#define WARM_WAIT_MS 1000u
static volatile int menu_on_panel;
static unsigned int closed_layout, closed_ms;

void Focalized_sessionMenuLeftOnPanel(void)
{
    closed_layout = FM_FocalHost_laidOutMark();
    closed_ms = FM_FocalHost_timestampMs();
    menu_on_panel = 1;
}

int Focalized_sessionMenuOnPanel(void)
{
    if (menu_on_panel && (FM_FocalHost_givenToStock() ?
            Focalized_sessionPlatformStockShown() :
            FM_FocalHost_presentedAfter(closed_layout))) menu_on_panel = 0;
    return menu_on_panel;
}

static int warm_waits(void)
{
    return Focalized_sessionMenuOnPanel() && FM_FocalHost_timestampMs() - closed_ms < WARM_WAIT_MS;
}

/* A mounted list app stays mounted while the session is closed in the FUJIMOD
 * style. Mounting it again opens it anew and lays out the whole menu (X-E2S:
 * about 570 ms on stock's UI task after each half-press and eye switch), so
 * stock's screens and a menu left on the panel only hold a new mount back. */
int Focalized_sessionWarmStays(void)
{
    return READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSED &&
        Focalized_fujimodStyle() && !FM_FocalHost_failed();
}

/* The list app is mounted where MENU opens it: closed, in the FUJIMOD style,
 * on the shooting display. */
static int menu_stays_on_display(enum Focalized_InputFocus focus)
{
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    if (Focalized_replacesStockMenu() && focus == FOCALIZED_INPUT_PLAYBACK) return 1;
#endif
    return focus == FOCALIZED_INPUT_SHOOTING;
}

int Focalized_sessionKeepsWarm(void)
{
    return Focalized_sessionRegistered() && Focalized_sessionWarmStays() &&
        menu_stays_on_display(Focalized_sessionStockFocus()) && !warm_waits();
}

/* The starting state: the root stock opens and its saved row. */
int Focalized_sessionMount(void)
{
    struct Focalized_AppOpening place;
    /* MENU can prepare a warm app on key down, before the shooting rows
     * are bound. Mounting then would keep the incomplete tree on reopen. */
    if (!Focalized_sessionRegistered()) return 1;
    int result = Focalized_sessionStockPrimePlace(&place);
    if (!result) result = open_view(place, 0, 0);
    if (result) return result;
    entry.model.root = Focalized_sessionStockOpeningRoot();
    entry.model.place = place;
#ifdef X70MOD_DEBUG
    Focalized_telemetryModel();
#endif
    return 0;
}

/* A latched failure gives the display owner to stock; MENU and Q retry the
 * runtime, so after one only the output itself keeps them stock's (kit 152d:
 * Q went to stock after every failure until MENU had opened the menu). */
static int entry_replaces_stock(void)
{
    if (!FM_FocalHost_failed()) return Focalized_replacesStockMenu();
    return Focalized_fujimodStyle() && FM_FocalDisplay_outputDrawn();
}

static unsigned int entry_blockers(void)
{
    enum FM_FocalDisplayState gl = FM_FocalHost_displayState();
    return (FM_FocalHost_tearingDown() ? FOCALIZED_ENTRY_TEARING_DOWN : 0) |
        (entry_replaces_stock() ? 0 : FOCALIZED_ENTRY_STYLE) |
        (gl == FM_FOCAL_DISPLAY_FAILED || gl == FM_FOCAL_DISPLAY_CLOSING ? FOCALIZED_ENTRY_GL : 0) |
        (FM_FocalHost_givenToStock() || Focalized_shootingLayerShown() ?
         0 : FOCALIZED_ENTRY_DISPLAY_SHOWN);
}

static int can_enter(void)
{
    return !entry_blockers();
}

/* MENU the menu cannot take at this moment: no one gets it, it is counted
 * with the open app's dropped keys (open_keys.c), and stock's hold that its
 * press started ends, as stock's own release would end it. */
static int drop(unsigned int phase, unsigned int reason)
{
    ++Focalized_inputKeysDropped;
    FM_LOG_TEXT("FUI key dropped", reason);
    if (Focalized_inputIsRelease(phase)) Focalized_inputEndMenuHold();
    return 1;
}

/* MENU pressed while the menu closes: stock would open its own menu beneath.
 * It is kept, once, and opens the menu when both the close and the key's
 * release are done. */
static struct {
    unsigned int key;
    unsigned char phase, waiting, released;
} kept_menu;

static void keep_menu(unsigned int key, unsigned int phase, int released)
{
    kept_menu.key = key;
    kept_menu.phase = (unsigned char)phase;
    kept_menu.released = (unsigned char)released;
    kept_menu.waiting = 1;
}

int Focalized_sessionKeepMenu(unsigned int key, unsigned int phase)
{
    const enum Focalized_InputFocus focus = Focalized_sessionStockFocus();
    /* Where MENU acts on its release, its press only names the key. */
    const int press = Focalized_inputPreparesMenu(key, phase, FOCALIZED_INPUT_SHOOTING);
    const int release = kept_menu.waiting && kept_menu.key == key && Focalized_inputIsRelease(phase);
    if (!press && !release && !Focalized_inputEntersMenu(key, phase, FOCALIZED_INPUT_SHOOTING)) return 0;
    /* Stock has a screen of its own up, which uses the key. */
    if (!release && (!entry_replaces_stock() || Focalized_customWbActive() ||
        (Focalized_sessionClose.stock == FOCALIZED_CLOSE_LEAVE_STOCK && !FM_FocalHost_failed() &&
         focus != FOCALIZED_INPUT_SHOOTING))) return 0;
    if (FM_FocalHost_failed()) return drop(phase, entry_blockers());
    if (Focalized_inputIsRelease(phase)) Focalized_inputEndMenuHold();
    keep_menu(key, phase, !press);
    FM_LOG_TEXT("FUI key kept", key | phase << 12);
    return 1;
}

void Focalized_sessionDropKeptMenu(void)
{
    if (!kept_menu.waiting) return;
    kept_menu.waiting = 0;
    Focalized_inputDropKey(kept_menu.key);
}

/* Key filter, closed: an entry stock would take itself. MENU shows the menu at
 * once: its warm frame is presented within this press, before any new layout.
 * On the shooting display the menu takes the key and stock stays on its own
 * screen. Returns 1 when GL took the key. */
static int open_menu(unsigned int key, unsigned int phase, int kept);
static int enter(unsigned int key, unsigned int phase, int kept)
{
    unsigned int before = READ(Focalized_sessionPhase);
    int entered = can_enter(), result = open_menu(key, phase, kept);
    /* Only keys that act: stock's own messages pass here several times a
     * second and would flood the event log. */
    if (!result && READ(Focalized_sessionPhase) == before) return 0;
    FM_LOG_TEXT("FUI key", key | phase << 12 |
        (unsigned int)Focalized_sessionStockFocus() << 20 | (unsigned int)entered << 28);
    FM_LOG_TEXT("FUI key result", READ(Focalized_sessionPhase) |
        Focalized_sessionPlatformStyleWord() << 8 | (unsigned int)result << 16);
    return result;
}

int Focalized_sessionOpenMenu(unsigned int key, unsigned int phase)
{
    if (kept_menu.waiting && kept_menu.key == key && Focalized_inputIsRelease(phase)) {
        keep_menu(key, phase, 1);
        FM_FocalHost_schedule();
        return 1;
    }
    return enter(key, phase, 0);
}

static int open_menu(unsigned int key, unsigned int phase, int kept)
{
    enum Focalized_InputFocus focus = Focalized_sessionStockFocus();
    enum FM_FocalDisplayState gl;
    int result;
    int menu = kept ? focus == FOCALIZED_INPUT_SHOOTING || focus == FOCALIZED_INPUT_PLAYBACK :
        Focalized_inputEntersMenu(key, phase, focus);
    int own_screen = menu && menu_stays_on_display(focus);
    int quick_menu = 0;
    FM_MenuId raw_row = FM_MENU_NONE;
    if (entry_replaces_stock()) {
        quick_menu = Focalized_inputEntersQ(key, phase, focus);
        if (Focalized_rawMenuRow && focus == FOCALIZED_INPUT_PLAYBACK &&
            Focalized_inputKey(key, phase) == FOCALIZED_KEY_QUICK_MENU) {
            raw_row = Focalized_rawMenuRow();
            menu = own_screen = raw_row != FM_MENU_NONE;
        }
    }
    unsigned int blockers = entry_blockers();
    /* Standby owns the display. Consume a menu key without queuing a show. */
    if (!FM_FocalHost_contextUsable() && Focalized_fujimodStyle() &&
        (menu || Focalized_inputEntersQ(key, phase, focus) || Focalized_inputIsQHold(key, phase, focus))) {
        FM_LOG_TEXT("FUI key dropped in standby", key);
        if (Focalized_inputIsRelease(phase)) Focalized_inputEndMenuHold();
        return 1;
    }
    /* Between the LCD and the viewfinder (FM_FOCAL_DISPLAY_HELD, about 420 ms
     * on the X-E2S) the old output is off and nothing is on the new one yet.
     * MENU and Q open the session at once, as stock opens its own menu during
     * the switch; only their page waits, and it is the new output's first
     * picture (output_switch.c), so it waits for no frame of stock's (a still
     * scene draws none: kit 134). A display not yet sized for the new output
     * shows from the opening step. Dropping them lost every MENU and Q pressed
     * 100-300 ms after the switch to the viewfinder (P0-5b, X-E2S camera run
     * 2026-12-13). */
    const enum FM_FocalDisplayHold output = FM_FocalDisplay_held();
    const int switching = output == FM_FOCAL_DISPLAY_HELD;
    const int entry_key = menu || Focalized_inputEntersQ(key, phase, focus) ||
        Focalized_inputIsQHold(key, phase, focus);
    /* GL is going from the menu to stock: the menu's key, but no display to open it on. */
    if (blockers) {
        if ((own_screen || quick_menu) && Focalized_fujimodStyle()) return drop(phase, blockers);
        return blockers == FOCALIZED_ENTRY_DISPLAY_SHOWN && menu ? drop(phase, blockers) : 0;
    }
#ifdef FOCALIZED_UI_EVENT_FN_HOLD
    if (Focalized_openFnHold(key)) return 1;
#endif
    if (entry_key && output == FM_FOCAL_DISPLAY_HELD_TO_FRAME) FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_FREE);
    if (quick_menu) {
        Focalized_sessionRetryRuntime();
        enum Focalized_QBegin result = Focalized_qSessionBegin();
        if (result == FOCALIZED_Q_ASSIGNED) return 0;
        if (result == FOCALIZED_Q_REFUSED) return 1;
        stock_screen_session = 1;
        entry.request.key = key;
        entry.request.phase = (unsigned char)phase;
        entry.request.quick_menu = (unsigned char)result;
        FM_FocalHost_touchOpen();
        Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
        return 1;
    }
    /* Stock is about to open its menu at its saved rows. A session that
     * closed while showing another root restored its own saved rows; put
     * back the neutral root's row it would otherwise have saved over. */
    Focalized_sessionStockRestoreSavedRow();
    /* Q, like MENU, retries GL after a failure; a failure during it goes to
     * stock. */
    if (Focalized_inputIsQHold(key, phase, focus)) {
        /* Stock's long Q press would open its own Q editor from REC. Open Q
         * instead; the app shows the assignment page while the key is down. */
        Focalized_sessionRetryRuntime();
        if (Focalized_directQOpen() == FOCALIZED_DIRECT_REFUSED) return 0;
        Focalized_sessionPlatformWithholdStockOutput();
        return 1;
    }
    if (Focalized_inputEntersQ(key, phase, focus)) {
        Focalized_sessionRetryRuntime();
        /* Q opens over stock's Q once it is ready (observe_scene). */
        Focalized_sessionPlatformWithholdStockOutput();
        return 0;
    }
    /* The app mounts at its entry key, not while stock owns the display. */
    if (Focalized_inputPreparesMenu(key, phase, focus) && !FM_FocalHost_warmAtStart())
        (void)FM_FocalHost_mountWarm();
    if (!menu) return 0;
    Focalized_sessionRetryRuntime();
    stock_screen_session = own_screen;
    /* A warm app may belong to a different root after PLAY switches displays. */
    if ((!FM_FocalHost_warmAtStart() || entry.model.root != Focalized_sessionStockOpeningRoot()) &&
        (result = FM_FocalHost_mountWarm())) {
        if (result < 0) return drop(phase, FOCALIZED_ENTRY_MOUNT);
        entry.model.root = 0;
    }
    /* A mount that failed while it laid the app out has started the
     * recovery already (CLOSING): the entry cannot begin in it, so the key
     * goes to no one and the recovery closes the session. */
    if (READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED)
        return drop(phase, FOCALIZED_ENTRY_MOUNT);
    entry.request.selection = 0;
    entry.request.over_menu = 0;
    /* Keep MENU with Focalized over a display it can host directly, even
     * while GL is starting. */
    gl = FM_FocalHost_displayState();
    if (own_screen && entry.model.root && raw_row == FM_MENU_NONE &&
        gl == FM_FOCAL_DISPLAY_RUNNING && !switching && !session_error) {
        result = FM_FocalHost_presentWarm();
        if (result < 0) session_error = result;
    } else if (!own_screen && (gl == FM_FOCAL_DISPLAY_RUNNING || gl == FM_FOCAL_DISPLAY_OPENING) &&
               focus != FOCALIZED_INPUT_PLAYBACK) {
        /* A display not yet sized for the new output shows from the opening
         * step, once stock's buffers follow. */
        if (gl == FM_FOCAL_DISPLAY_RUNNING && !switching && (result = FM_FocalHost_presentWarm()) < 0) {
            session_error = result;
            return 0;
        }
        entry.request.over_menu = 1;
    }
    if (entry_taken() && Focalized_inputIsRelease(phase)) Focalized_inputEndMenuHold();
    if (raw_row == FM_MENU_NONE && (gl == FM_FOCAL_DISPLAY_RUNNING || gl == FM_FOCAL_DISPLAY_OPENING)) {
        Focalized_sessionPlatformWithholdStockOutput();
    }
    entry.request.key = key;
    entry.request.phase = (unsigned char)phase;
    entry.request.raw_row = raw_row;
    entry.request.revision = FM_FocalHost_inputMark();
    FM_FocalHost_touchOpen();
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
#ifdef X70MOD_DEBUG
    Focalized_telemetryBeginSession(key, phase);
#endif
    return entry_taken();
}

/* Stock or another filter consumed MENU: stock keeps its context. */
void Focalized_sessionEntryResult(unsigned int key, unsigned int phase, int consumed)
{
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPENING && key == entry.request.key &&
        !entry_taken() && phase == entry.request.phase && consumed)
        Focalized_sessionRequestClose(1);
}

unsigned int Focalized_sessionMenuEntry(void) { return READ(entry.request.key); }

int Focalized_sessionOpeningQuickMenu(void) { return READ(entry.request.quick_menu) != 0; }

/* Stock took the entry press: its release is stock's too, or stock sees the
 * key held (a held MENU/OK locks the controls). */
int Focalized_sessionEntryKeyIsStock(unsigned int key)
{
    return READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPENING &&
        key == READ(entry.request.key) && !entry_taken();
}

void Focalized_sessionEntryClear(void)
{
    WRITE(entry.request.key, 0);
    entry.request.selection = 0;
    entry.request.place_valid = 0;
    entry.request.prepared = 0;
    entry.request.over_menu = 0;
    entry.request.quick_menu = 0;
    entry.request.raw_row = FM_MENU_NONE;
}

/* The app's selection is the user's only once the app has opened: a closed
 * app holds its warm mount's row, while stock's cursor is the user's. Opening
 * over stock's menu moves that cursor first, so it goes back to the request's. */
const struct Focalized_MenuItem *Focalized_sessionRecoverySelection(unsigned int *tab_rail)
{
    enum Focalized_SessionState phase = READ(Focalized_sessionPhase);
    *tab_rail = 0;
    if (phase == FOCALIZED_SESSION_CLOSED) return 0;
    if (phase == FOCALIZED_SESSION_OPENING && !entry.request.key && !entry.request.prepared) {
        *tab_rail = entry.request.tab_rail;
        return entry.request.selection;
    }
    return Focalized_sessionSelection(tab_rail);
}

static int open_from_stock(int restore)
{
    struct Focalized_AppOpening place;
    int result;
    /* Restoring the neutral row first takes stock out of a popup or the
     * rail: keep the place the request captured before that. */
    if (restore && entry.request.place_valid) place = entry.request.place;
    else {
        result = Focalized_sessionStockOpenPlace(&place);
        if (result) return result;
    }
    result = open_view(place, restore ? entry.request.selection : 0,
                       restore ? entry.request.tab_rail : 0);
    if (result) return result;
    entry.model.root = Focalized_sessionStockNode();
    entry.model.place = place;
#ifdef X70MOD_DEBUG
    Focalized_telemetryModel();
#endif
    return 0;
}

/* Stock's menu has opened under MENU's app. Its cursor is the neutral one;
 * an app whose starting state guessed another root, or another row before
 * any input, opens again at stock's. */
static int stock_menu_opened(void)
{
    struct Focalized_AppOpening place;
    if (Focalized_sessionStockNode() != entry.model.root) return open_from_stock(0);
    if (Focalized_sessionStockLocate(&place)) return 0;
    if (FM_FocalHost_inputSince(entry.request.revision) ||
        same_place(&place, &entry.model.place))
        return 0;
    entry.model.place = place;
    return open_view(place, 0, 0);
}

/* OPENING after MENU: a session on its own display starts with GL.
 * When stock owns the entry, wait for its menu before showing the app. */
static enum FM_FocalStep menu_opening_step(void)
{
    struct Focalized_StockState state;
    int result;
    if (entry.request.raw_row != FM_MENU_NONE && !entry.request.prepared) {
        struct Focalized_AppOpening place;
        result = Focalized_sessionStockPrimePlace(&place);
        if (result || place.depth >= FOCALIZED_OPENING_DEPTH || !Focalized_rawMenuBegin()) {
            Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
            return FM_FOCAL_IDLE;
        }
        place.row = FM_MENU_NONE;
        place.path[place.depth++] = entry.request.raw_row;
        result = open_view(place, 0, 0);
        if (result) {
            Focalized_rawMenuAbandon();
            Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
            return FM_FOCAL_IDLE;
        }
        entry.model.root = Focalized_sessionStockOpeningRoot();
        entry.model.place = place;
        entry.request.prepared = 1;
    }
    /* The warm mount MENU could not make. */
    if (!entry.model.root) {
        result = Focalized_sessionMount();
        if (result > 0) {
            FM_FocalHost_schedule();
            return FM_FOCAL_IDLE;
        }
        if (result < 0) {
            FM_FocalHost_fail(result);
            return FM_FOCAL_IDLE;
        }
        FM_FocalHost_redraw();
    }
    Focalized_stockClassify(&state);
    /* The menu took MENU: stock stays on its own screen. */
    if (entry_taken()) {
        const enum FM_FocalDisplayState gl = FM_FocalHost_displayState();
        if (gl == FM_FOCAL_DISPLAY_FAILED || gl == FM_FOCAL_DISPLAY_CLOSED) {
            Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
            return FM_FOCAL_IDLE;
        }
        if (gl == FM_FOCAL_DISPLAY_RUNNING) {
            result = FM_FocalHost_displayHidden() ? FM_FocalHost_show() : 0;
            if (result < 0) {
                FM_FocalHost_fail(result);
                return FM_FOCAL_IDLE;
            }
            if (result) FM_FocalHost_schedule();
            else {
                Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
            }
        }
    /* A mod canvas or stock page took MENU: stock keeps its context. */
    } else if (state.screen == FOCALIZED_STOCK_CANVAS || state.screen == FOCALIZED_STOCK_MENU_PAGE) {
        Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
        return FM_FOCAL_IDLE;
    } else if ((state.screen == FOCALIZED_STOCK_Q || state.screen == FOCALIZED_STOCK_MENU) &&
        FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_RUNNING) {
        result = stock_menu_opened();
        if (!result && FM_FocalHost_displayHidden()) result = FM_FocalHost_show();
        if (result < 0) {
            FM_FocalHost_fail(result);
            return FM_FOCAL_IDLE;
        }
        if (result) FM_FocalHost_schedule();
        else Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
    }
    if (Focalized_sessionAppStatus() == FOCALIZED_APP_CLOSE) {
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
        return FM_FOCAL_IDLE;
    }
    if (Focalized_sessionAppStatus() == FOCALIZED_APP_WAIT) {
        FM_FocalHost_schedule();
        return FM_FOCAL_IDLE;
    }
    return FM_FOCAL_LAYOUT;
}

/* OPENING over stock's own context (Q, or stock's menu on registration or
 * a style switch): stock's input stays stock's until the app shows. */
static enum FM_FocalStep stock_opening_step(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (entry.request.prepared) {
        enum Focalized_AppStatus status = Focalized_sessionAppStatus();
        if (status == FOCALIZED_APP_CLOSE || !Focalized_sessionStockActive()) {
            Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
            return FM_FOCAL_IDLE;
        }
        if (status == FOCALIZED_APP_WAIT) {
            FM_FocalHost_schedule();
            return FM_FOCAL_IDLE;
        }
        if (!FM_FocalHost_layoutCurrent())
            return FM_FOCAL_LAYOUT;
        int result = FM_FocalHost_displayHidden() ? FM_FocalHost_show() : 0;
        if (result > 0) FM_FocalHost_schedule();
        else if (result < 0) FM_FocalHost_fail(result);
        else {
            FM_FocalHost_touchOpen();
            Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
        }
        return FM_FOCAL_IDLE;
    }
    /* A stock takeover without a saved selection can only open a root menu
     * or Q. A different stock page may have replaced Q while it opened; that
     * controller owns its own screen and must not leave this session pending. */
    if (!entry.request.selection &&
        (!Focalized_sessionStockActive() || state.screen == FOCALIZED_STOCK_MENU_PAGE)) {
        Focalized_sessionGo(FOCALIZED_HANDOVER_ABANDONED);
        return FM_FOCAL_IDLE;
    }
    if (entry.request.selection) {
        enum Focalized_StockStatus status = Focalized_sessionStockRestore();
        if (status == FOCALIZED_STOCK_WAITING) return FM_FOCAL_IDLE;
        if (status == FOCALIZED_STOCK_FAILED) {
            FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_STOCK_RESTORE);
            return FM_FOCAL_IDLE;
        }
    }
    if (FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_RUNNING &&
        (state.screen == FOCALIZED_STOCK_Q || state.screen == FOCALIZED_STOCK_MENU)) {
        int result = open_from_stock(entry.request.selection != 0);
        if (result > 0) FM_FocalHost_schedule();
        else if (result < 0) FM_FocalHost_fail(result);
        else {
            /* Declare the app behind stock. Its work gets a chance to
             * sample the native controller before the display is shown. */
            entry.request.prepared = 1;
            FM_FocalHost_schedule();
            return FM_FOCAL_LAYOUT;
        }
    } else if (state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q) {
        FM_FocalHost_schedule();
    }
    return FM_FOCAL_IDLE;
}

static enum FM_FocalStep quick_menu_opening_step(void)
{
    int result;
    if (entry.request.quick_menu == FOCALIZED_Q_DEFERRED) {
        /* Registration finished. Check again in case Q was reassigned
         * or stock left shooting while the key waited. */
        if (Focalized_qSessionBegin() != FOCALIZED_Q_OPENED) {
            Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
            return FM_FOCAL_IDLE;
        }
        entry.request.quick_menu = FOCALIZED_Q_OPENED;
    }
    if (!entry.request.prepared) {
        struct Focalized_AppOpening place = {0};
        result = Focalized_sessionOpenApp(FOCALIZED_APP_Q, place, FOCALIZED_APP_WAIT);
        if (result < 0) FM_FocalHost_fail(result);
        else {
            entry.request.prepared = 1;
            FM_FocalHost_schedule();
            return FM_FOCAL_LAYOUT;
        }
        return FM_FOCAL_IDLE;
    }
    if (Focalized_sessionAppStatus() == FOCALIZED_APP_CLOSE) {
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
        return FM_FOCAL_IDLE;
    }
    if (Focalized_sessionAppStatus() == FOCALIZED_APP_OPEN &&
        FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_RUNNING) {
        result = FM_FocalHost_displayHidden() ? FM_FocalHost_show() : 0;
        if (result < 0) FM_FocalHost_fail(result);
        else if (!result) Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
    }
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPENING) {
        FM_FocalHost_schedule();
    }
    return FM_FOCAL_LAYOUT;
}

enum FM_FocalStep Focalized_sessionOpeningStep(void)
{
    /* Keep the accepted press in OPENING. Registration runs in the
     * background after the shooting menu is bound. Yield to that work,
     * retaining the ordinary opening timeout and capture cancellation. */
    if (Focalized_sessionMenuEntry() && !Focalized_sessionRegistered()) {
        FM_FocalHost_wait(1);
        FM_FocalHost_schedule();
        return FM_FOCAL_IDLE;
    }
    if (Focalized_sessionOpeningQuickMenu()) return quick_menu_opening_step();
    if (Focalized_sessionMenuEntry()) return menu_opening_step();
    return stock_opening_step();
}

/* Closing after MENU: stock's menu opens before it can close. */
enum Focalized_StockStatus Focalized_sessionStockMenuOpening(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    struct Focalized_AppOpening place;
    if (!Focalized_sessionMenuEntry() || entry_taken()) return FOCALIZED_STOCK_RESUME;
    if (state.screen != FOCALIZED_STOCK_CANVAS && state.screen != FOCALIZED_STOCK_MENU_PAGE &&
        state.screen != FOCALIZED_STOCK_Q && state.screen != FOCALIZED_STOCK_MENU)
        return FOCALIZED_STOCK_WAITING;
    Focalized_sessionEntryClear();
    if (state.screen == FOCALIZED_STOCK_Q || state.screen == FOCALIZED_STOCK_MENU)
        (void)Focalized_sessionStockLocate(&place);
    return FOCALIZED_STOCK_RESUME;
}

/* Closed: stock's Q opens the Q app. */
void Focalized_sessionClosedStep(void)
{
    struct Focalized_StockState state;
    Focalized_sessionRetireWarm();
    /* Stock has finished closing: put back the neutral root's saved row
     * before the warm app is primed from it. */
    Focalized_sessionStockRestoreSavedRow();
    Focalized_stockClassify(&state);
    /* A warm app that has not laid out yet is the mount's work, not a
     * session's: its first layout makes the storage it keeps while closed,
     * so no session starts on top of that layout. */
    if (Focalized_sessionMounted() && !FM_FocalHost_failed() &&
        FM_FocalHost_laidOutMark() == 0) {
        FM_FocalHost_schedule();
        return;
    }
    /* The registration's reinstall check: stock's menu was already open. */
    if (entry.registration == REGISTRATION_TAKEOVER_PENDING) {
        entry.registration = REGISTRATION_SETTLED;
        if (Focalized_sessionStockActive()) (void)Focalized_sessionRequestStockEntry(0);
    }
    if (kept_menu.waiting && kept_menu.released) {
        kept_menu.waiting = 0;
        if (!enter(kept_menu.key, kept_menu.phase, 1)) Focalized_inputDropKey(kept_menu.key);
        if (READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED) return;
    }
    if (state.screen == FOCALIZED_STOCK_Q_OPENING || state.screen == FOCALIZED_STOCK_Q)
        (void)Focalized_sessionRequestStockEntry(0);
    else if (state.screen == FOCALIZED_STOCK_MENU && !Focalized_sessionPlatformStockMenuClosing())
        /* A command of the closed app can leave stock's menu open: a screen
         * the row opened over the shooting display returns to the menu, not
         * to the app that ran it (TONE CURVE). The style still replaces
         * stock's menu, so take it over at the row it shows. A menu being
         * closed is the user's own exit and stays closed. */
        (void)Focalized_sessionRequestStockEntry(1);
}

int Focalized_sessionRequestStockEntry(int restored_root)
{
    if (FM_FocalHost_failed() || !Focalized_replacesStockMenu())
        return 0;
    if (READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED)
        return READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPENING;
    entry.request.key = 0;
    entry.request.selection = 0;
    entry.request.place_valid = 0;
    if (restored_root) {
        entry.request.selection = Focalized_sessionStockCaptureSelection(&entry.request.tab_rail);
        if (!entry.request.selection) return 0;
        entry.request.place_valid =
            Focalized_sessionStockLocate(&entry.request.place) == 0;
    }
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_STOCK);
    return 1;
}

/* Copy the requested route before publishing it to OPENING: the caller may
 * submit another request while the app is being laid out. The stock capture
 * establishes the root and row the menu will return to on close. */
int Focalized_sessionRequestRoute(const struct Focalized_MenuItem *selection)
{
    enum { ROUTE_PARENTS = 9 };
    static struct Focalized_MenuItem route;
    static struct Focalized_NativeParent parents[ROUTE_PARENTS];
    if (!selection || selection->native_parent_count > ROUTE_PARENTS ||
        !Focalized_sessionRequestStockEntry(1)) return 0;
    Focalized_MenuItem_copy(&route, selection);
    if (selection->native_parent_count)
        memcpy(parents, selection->native_parents,
               selection->native_parent_count * sizeof *parents);
    route.native_parents = parents;
    entry.request.selection = &route;
    entry.request.tab_rail = 0;
    return 1;
}

/* An entry that no key started: a route opened over the shooting display. */
#define ROUTE_ENTRY_KEY 0xffffffffu

int Focalized_sessionOpenAt(struct Focalized_AppOpening place, const struct x70_menu_node *root,
                            const struct Focalized_MenuItem *selection)
{
    int result;
    /* The open menu moves to the place. */
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPEN) {
        result = open_view(place, selection, 0);
        if (result) return result;
        entry.model.root = root;
        entry.model.place = place;
        return 0;
    }
    if (READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED || !can_enter() ||
        FM_FocalHost_displayState() != FM_FOCAL_DISPLAY_RUNNING)
        return FOCALIZED_SESSION_ERROR_VIEW_OPEN;
    Focalized_sessionStockRestoreSavedRow();
    session_error = 0;
    result = open_view(place, selection, 0);
    if (result) return result;
    entry.model.root = root;
    entry.model.place = place;
    entry.request.selection = 0;
    entry.request.place_valid = 0;
    entry.request.prepared = 0;
    stock_screen_session = 1;
    entry.request.key = ROUTE_ENTRY_KEY;
    entry.request.revision = FM_FocalHost_inputMark();
    FM_FocalHost_touchOpen();
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
    return 0;
}

/* Fn to stock: position stock's cursor at the app's selection, then leave
 * stock's menu open as the display goes back to stock. */
void Focalized_sessionReleaseToStock(void)
{
    if (Focalized_sessionAppOpen()) {
        unsigned int tab_rail;
        const struct Focalized_MenuItem *selection = Focalized_sessionSelection(&tab_rail);
        Focalized_sessionStockRecoveryBegin(selection, tab_rail);
    }
    Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
}

/* Fn to FUJIMOD: open the app at stock's selection (or over stock's Q).
 * Choosing FUJIMOD asks for the app as MENU does, so it retries after a
 * failure. */
void Focalized_sessionOpenStock(void)
{
    struct Focalized_StockState state;
    Focalized_sessionRetryRuntime();
    Focalized_stockClassify(&state);
    if (Focalized_sessionRequestStockEntry((state.screen != FOCALIZED_STOCK_Q_OPENING && state.screen != FOCALIZED_STOCK_Q)))
        Focalized_sessionPlatformWithholdStockOutput();
}

int Focalized_sessionRegistered(void)
{
    return READ(entry.registration) != REGISTRATION_NONE;
}

int Focalized_sessionRegister(void)
{
    unsigned int observer_stack_bytes = Focalized_sessionPlatformObserverStackBytes();
    unsigned char *observer_stack = 0;
    int result;
    if (entry.registration != REGISTRATION_NONE) return FOCALIZED_SESSION_ERROR_INVALID_CONFIG;
    result = Focalized_sessionPlatformObserverStack(&observer_stack);
    if (result) return result;
    if (observer_stack) {
        memset(observer_stack, 0x5a, observer_stack_bytes);
        memset(observer_stack, 0xa5, 32);
    }
    session_error = Focalized_sessionPlatformObserve(observer_stack);
    if (session_error) return session_error;
    /* A registration over an open stock menu (a reinstall) takes it over at
     * the host's first frame step, once overlay48 is resident. */
    WRITE(entry.registration, REGISTRATION_TAKEOVER_PENDING);
    return 0;
}
