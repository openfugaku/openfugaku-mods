/* A closing app keeps the display until stock is back on its own screen.
 *
 * Stock retires its menu cursor and reports the shooting display before its
 * scene leaves RECMENU. Releasing the display in either part of that gap let
 * stock paint its own shooting menu after the user had left the Focalized UI
 * menu, so the media check saw a stock-owned frame of a page Focalized UI
 * replaces. This runs the production close step for both request paths with
 * an explicit stock state: the menu beneath the app, that scene with the
 * cursor retired, that state reporting the shooting display, and the
 * shooting display itself.
 */
#define X70MOD_H
#include "fm_mod_declarations.h"
#define X70_INIT_LATE(fn) static void (*const host_init)(void) __attribute__((unused)) = fn
#define FM_LOG_H
static unsigned int logged_scene, logged_node;
#define FM_LOG_TEXT(text, value) log_text(text, (unsigned int)(value))
static void log_text(const char *text, unsigned int value);
#include "../session_close.c"
#include "../session_input.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int session_error;
enum Focalized_SessionState Focalized_sessionPhase = FOCALIZED_SESSION_OPEN;
struct Focalized_SessionClose Focalized_sessionClose;
static enum Focalized_StockScreen stock_screen = FOCALIZED_STOCK_MENU;
/* Stock's scene is its own, not a menu page it is leaving. */
static int stock_settled, returning_to_shooting;
static int shooting_layer_shown;
static unsigned int releases, hidden = 1, waits, schedules, menus_left;
static unsigned int preserve_selection;
static unsigned int stock_identity;
static const struct x70_menu_node *stock_node;
const struct x70_menu_node *Focalized_sessionStockNode(void) { return stock_node; }
static void log_text(const char *text, unsigned int value)
{
    if (!strcmp(text, "FUI close stopped at scene")) logged_scene = value;
    if (!strcmp(text, "FUI close stopped at node")) logged_node = value;
}
static unsigned int stock_closes, recoveries, saved_selection;
static int failed, fail_error;
static unsigned int now_ms;
/* Stock's side of the handover: each step it takes changes this. */
static unsigned int stock_progress;
static enum Focalized_CustomWbView custom_wb;
enum Focalized_CustomWbView Focalized_customWbView(void) { return custom_wb; }

#include "../session_handover.c"
/* The handover machine's real table; a cause it refuses fails the check. */
void Focalized_sessionGo(enum Focalized_HandoverCause cause)
{
    const int next = Focalized_handoverNext(Focalized_sessionPhase, cause);
    assert(next != FOCALIZED_HANDOVER_ILLEGAL);
    if (next == FOCALIZED_HANDOVER_STAY) return;
    if (next == FOCALIZED_SESSION_CLOSING && Focalized_sessionPhase != FOCALIZED_SESSION_CLOSING)
        Focalized_sessionCloseStart(now_ms);
    Focalized_sessionPhase = (enum Focalized_SessionState)next;
}
unsigned int FM_FocalHost_timestampMs(void) { return now_ms; }
void FM_FocalHost_fail(int error) { failed = 1; fail_error = error; }
void Focalized_sessionMenuLeftOnPanel(void) { ++menus_left; }
int FM_FocalHost_givenToStock(void) { return hidden; }
enum Focalized_StockStatus Focalized_sessionStockMenuOpening(void) { return FOCALIZED_STOCK_RESUME; }
enum Focalized_StockStatus Focalized_sessionStockRecoveryStep(void) { return FOCALIZED_STOCK_RESUME; }
void Focalized_sessionStockRecoveryBegin(const struct Focalized_MenuItem *item, unsigned int tab_rail)
{
    (void)item; (void)tab_rail;
    ++recoveries;
}
void Focalized_stockClassify(struct Focalized_StockState *out)
{
    *out = (struct Focalized_StockState){.screen = stock_screen, .identity = stock_identity};
}
void Focalized_sessionStockSaveSelection(void) { ++saved_selection; }
void Focalized_sessionStockKeepSelection(void) { ++preserve_selection; }
/* These close cases have no pending stock-root synchronization. */
int Focalized_sessionStockFollowRoot(int start) { (void)start; return 0; }
int Focalized_sessionStockReturnOwnScreen(void) { return returning_to_shooting; }
unsigned int Focalized_sessionStockProgress(void) { return stock_progress; }
void Focalized_sessionStockCancelHandoff(void) {}
int Focalized_sessionStockHandingOff(void) { return 0; }
void Focalized_sessionStockHandoff(const struct Focalized_MenuItem *item) { (void)item; }
/* Stock's menu cursor, then its scene: the retired cursor of a scene that
 * has not left the menu is neither. */
int Focalized_sessionStockActive(void) { return stock_screen == FOCALIZED_STOCK_MENU; }
int Focalized_sessionStockSettledOnOwnScreen(void)
{
    return stock_settled;
}
enum Focalized_StockStatus Focalized_sessionStockClose(void) { ++stock_closes; return FOCALIZED_STOCK_RESUME; }
const struct Focalized_MenuItem *Focalized_sessionRecoverySelection(unsigned int *tab_rail)
{
    (void)tab_rail;
    return 0;
}
int FM_FocalHost_keysHeld(void) { return 0; }
int FM_FocalHost_failed(void) { return failed; }
void FM_FocalHost_wait(unsigned int ticks) { (void)ticks; ++waits; }
void FM_FocalHost_schedule(void) { ++schedules; }
void FM_FocalHost_close(void) { hidden = 1; }
void FM_FocalHost_release(void) { ++releases; hidden = 1; }
int Focalized_shootingLayerShown(void) { return shooting_layer_shown; }
int FM_FocalHost_displayHidden(void) { return hidden; }
int FM_FocalHost_displayReleased(void) { return releases != 0; }
enum FM_FocalDisplayState FM_FocalHost_displayState(void) { return FM_FOCAL_DISPLAY_RUNNING; }

static void reset(void)
{
    Focalized_sessionPhase = FOCALIZED_SESSION_OPEN;
    stock_screen = FOCALIZED_STOCK_MENU;
    stock_settled = returning_to_shooting = 0;
    shooting_layer_shown = 0;
    releases = waits = schedules = preserve_selection = menus_left = 0;
    stock_closes = recoveries = saved_selection = stock_screen_session = 0;
    failed = fail_error = 0;
    now_ms = 1000u;
    stock_progress = 0;
    custom_wb = FOCALIZED_CWB_NONE;
    Focalized_sessionClose = (struct Focalized_SessionClose){
        FOCALIZED_CLOSE_STOCK, FOCALIZED_CLOSE_RELEASE_FRAME};
    /* The open app owns the display: its frame is what stock would paint over. */
    hidden = 0;
}

/* A picker choice just applied and MENU closes stock's menu with the app:
 * the camera's own close, which keeps GL's frame. */
static void menu_close(void)
{
    Focalized_sessionFollowStockClose();
    Focalized_sessionInputDrain();
}

/* The same choice, then OK dismisses the app itself. */
static void ok_close(void)
{
    Focalized_sessionAppExited(FOCALIZED_APP_EXIT_DISMISS, 0);
    Focalized_sessionInputDrain();
}

static void playback_close(void)
{
    Focalized_sessionAppExited(FOCALIZED_APP_EXIT_PLAYBACK, 0);
    Focalized_sessionInputDrain();
}

static void check(const char *path, void (*close)(void), int layer_shown)
{
    reset();
    shooting_layer_shown = layer_shown;
    close();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    assert(Focalized_sessionClose.frame == FOCALIZED_CLOSE_RETAIN_FRAME);

    /* Stock's cursor is gone but its scene is still the shooting menu: the
     * display must stay Focalized UI's, or stock's menu paints. */
    stock_screen = FOCALIZED_STOCK_OTHER;
    for (int i = 0; i < 30; ++i) Focalized_sessionCloseStep();
    assert(releases == 0);
    assert(!hidden);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    /* The step's timer spaces the next one: a sleep holds up stock's keys. */
    assert(!waits && schedules > 0);

    /* Stock's record state reports the shooting display before its scene
     * leaves RECMENU; pixels painted now are the menu's, so the frame stays. */
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    for (int i = 0; i < 10; ++i) Focalized_sessionCloseStep();
    assert(releases == 0);
    assert(!hidden);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);

    /* Stock is back on its own scene: the retained frame goes and the app is
     * closed. */
    stock_settled = 1;
    Focalized_sessionCloseStep();
    assert(releases == (layer_shown ? 0u : 1u));
    assert(hidden == !layer_shown);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    /* The menu's last frame stays on the panel until the next owner draws. */
    assert(menus_left == 1);
    printf("%s: %s the shooting layer display\n", path,
           layer_shown ? "kept" : "released");
}

int main(void)
{
    check("MENU", menu_close, 0);
    check("OK", ok_close, 0);
    check("MENU with shooting layer", menu_close, 1);
    check("OK with shooting layer", ok_close, 1);

    /* Already in live view when the app closes: no waiting at all. */
    reset();
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    stock_settled = 1;
    Focalized_sessionAppExited(FOCALIZED_APP_EXIT_DISMISS, 0);
    Focalized_sessionInputDrain();
    Focalized_sessionCloseStep();
    assert(releases == 1 && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("close: 3 paths\n");

    /* BACK closes the menu and the display fails before stock has closed its
     * own: stock's menu still closes instead of staying open under the app. */
    reset();
    ok_close();
    failed = 1;
    Focalized_sessionRecover(-35);
    assert(session_error == -35 && !recoveries);
    releases = 1; /* the host closed the failed display */
    Focalized_sessionCloseStep();
    assert(stock_closes == 1 && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    stock_settled = 1;
    Focalized_sessionCloseStep();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);

    /* A failure while the menu is open gives it to stock, still open. */
    reset();
    failed = 1;
    Focalized_sessionRecover(-35);
    releases = 1;
    Focalized_sessionCloseStep();
    assert(recoveries == 1 && !stock_closes && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("failure: 2 paths\n");

    /* Stock never leaves its menu: CLOSING gives the display to stock at its
     * deadline and records why, instead of waiting for ever. */
    reset();
    stock_identity = 0x417a017au;
    stock_node = (const struct x70_menu_node *)(uintptr_t)0xa9f89cu;
    ok_close();
    for (int i = 0; i < 30; ++i) Focalized_sessionCloseStep();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING && !failed);
    now_ms += FOCALIZED_CLOSE_LIMIT_MS;
    Focalized_sessionCloseStep();
    assert(fail_error == FOCALIZED_SESSION_ERROR_CLOSE_TIMEOUT && releases == 1 && hidden);
    assert(logged_scene == 0x417a017au && logged_node == 0xa9f89cu);
    assert(Focalized_sessionClose.stock == FOCALIZED_CLOSE_LEAVE_STOCK);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("close: deadline gives the display to stock\n");

    /* MENU STYLE STOCK chosen on Focal's SET-UP page (#4108): the close hands
     * over through stock steps in a row (SET-UP back to the shooting display,
     * stock's menu opening there, its positioning back into SET-UP), each
     * well inside its own wait but longer than one limit in all on the
     * camera. Each step stock takes restarts the deadline: the close
     * completes and nothing fails. */
    reset();
    stock_screen = FOCALIZED_STOCK_OTHER;
    returning_to_shooting = 1;
    ok_close();
    for (int step = 0; step < 4; ++step) {
        now_ms += FOCALIZED_CLOSE_LIMIT_MS - 500u;
        ++stock_progress;
        Focalized_sessionCloseStep();
        assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING && !failed);
    }
    returning_to_shooting = 0;
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    stock_settled = 1;
    Focalized_sessionCloseStep();
    assert(!failed && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("close: stock's steps restart the deadline\n");

    /* Stock that keeps moving but never settles still gets the display by
     * the total limit. */
    reset();
    stock_screen = FOCALIZED_STOCK_OTHER;
    returning_to_shooting = 1;
    ok_close();
    const unsigned int started = now_ms;
    while (Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING) {
        assert(now_ms - started < FOCALIZED_CLOSE_TOTAL_LIMIT_MS + 1000u);
        now_ms += 1000u;
        ++stock_progress;
        Focalized_sessionCloseStep();
    }
    assert(fail_error == FOCALIZED_SESSION_ERROR_CLOSE_TIMEOUT &&
           now_ms - started >= FOCALIZED_CLOSE_TOTAL_LIMIT_MS);
    printf("close: the total limit ends a close stock never settles\n");

    /* A close during a CUSTOM WB measurement waits for stock to leave it, then
     * goes on as any other. */
    reset();
    custom_wb = FOCALIZED_CWB_WAIT;
    ok_close();
    now_ms += FOCALIZED_CLOSE_LIMIT_MS - 500u;
    ++stock_progress;
    Focalized_sessionCloseStep();
    now_ms += FOCALIZED_CLOSE_LIMIT_MS - 500u;
    Focalized_sessionCloseStep();
    assert(!failed && releases == 0 && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    custom_wb = FOCALIZED_CWB_NONE;
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    stock_settled = 1;
    Focalized_sessionCloseStep();
    assert(!failed && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);

    /* One stock never leaves ends at the deadline too. */
    reset();
    custom_wb = FOCALIZED_CWB_WAIT;
    ok_close();
    now_ms += FOCALIZED_CLOSE_LIMIT_MS;
    Focalized_sessionCloseStep();
    assert(fail_error == FOCALIZED_SESSION_ERROR_CLOSE_TIMEOUT && releases == 1 && hidden);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("CUSTOM WB: 2 paths\n");

    /* PLAYBACK preserves stock's controller; overlay content must not keep
     * the GL display visible over the playback screen. */
    reset();
    shooting_layer_shown = 1;
    stock_screen = FOCALIZED_STOCK_PLAYBACK;
    stock_settled = 1;
    playback_close();
    Focalized_sessionCloseStep();
    assert(releases == 1 && hidden && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("PLAYBACK with shooting layer: released display\n");
    /* Closing a cursor-free SET-UP waits for the native return to shooting. */
    reset();
    stock_screen = FOCALIZED_STOCK_OTHER;
    returning_to_shooting = 1;
    ok_close();
    Focalized_sessionCloseStep();
    assert(releases == 0 && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    returning_to_shooting = 0;
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    stock_settled = 1;
    Focalized_sessionCloseStep();
    assert(releases == 1 && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    reset();
    stock_screen_session = 1;
    stock_screen = FOCALIZED_STOCK_OTHER;
    returning_to_shooting = 1;
    Focalized_sessionRecover(-1);
    assert(Focalized_sessionClose.stock == FOCALIZED_CLOSE_STOCK &&
           recoveries == 0 && saved_selection == 1);
    Focalized_sessionCloseStep();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    returning_to_shooting = 0;
    hidden = 1;
    Focalized_sessionCloseStep();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    printf("close: 5 paths\n");
    return 0;
}
