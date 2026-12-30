/* Focalized_sessionGo against the handover machine, as the camera runs it:
 * an illegal cause leaves the phase, is counted and logged, and fails the
 * runtime at the next frame step; a close during CLOSING runs its entry work
 * again but keeps its first deadline; the input and display owners the
 * key filter and stock's scene claims read follow the phase. The frame step
 * hands an explicit menu route to the phase as an event that CLOSED and OPEN
 * take in place of their step, and keeps OPENING's wake armed until its
 * limit. */
#define X70MOD_H
#include "fm_mod_declarations.h"
#define FM_LOG_H
#include <string.h>
static unsigned int illegal_logs, stays_logged;
static void log_text(const char *text)
{
    if (!strcmp(text, "FUI handover illegal")) ++illegal_logs;
    if (!strcmp(text, "FUI phase stays")) ++stays_logged;
}
#define FM_LOG_TEXT(text, value) ((void)(value), log_text(text))
/* The phase's record in the event ring (session_log.c): one a change. */
static unsigned int phase_records, phase_from, phase_next, phase_cause;
void Focalized_logPhase(unsigned int from, unsigned int next, unsigned int cause);
void Focalized_logPhase(unsigned int from, unsigned int next, unsigned int cause)
{
    ++phase_records;
    phase_from = from;
    phase_next = next;
    phase_cause = cause;
}
#define FOCALIZED_HANDOVER_ASSERT 0
#include "../../session.c"
#include <assert.h>
#include <stdio.h>

int session_error;
unsigned int stock_screen_session;
static unsigned int now_ms, releases, closings, menu_entry, scenes_released;
static enum Focalized_StockScreen stock_screen = FOCALIZED_STOCK_SHOOTING;

FM_MenuId FM_Menu_getRootId(void) { return 1; }
int Focalized_fujimodStyle(void) { return 1; }
static int runtime_failed;
int FM_FocalHost_failed(void) { return runtime_failed; }
/* MENU kept while closing (session_lifecycle.c). */
static unsigned int menus_dropped;
void Focalized_sessionDropKeptMenu(void) { ++menus_dropped; }
int FM_FocalHost_tearingDown(void) { return 0; }
int Focalized_MenuStack_depth(void) { return 1; }
enum Focalized_InputFocus Focalized_sessionStockFocus(void) { return FOCALIZED_INPUT_SHOOTING; }
void Focalized_stockClassify(struct Focalized_StockState *out)
{
    *out = (struct Focalized_StockState){.mode = FOCALIZED_STOCK_MODE_RECORD, .screen = stock_screen};
}
unsigned int Focalized_sessionMenuEntry(void) { return menu_entry; }
int Focalized_sessionStockClaims(unsigned int scene) { (void)scene; return 1; }
int Focalized_shootingLayerShown(void) { return 0; }
void Focalized_qSessionEnd(int commit) { (void)commit; }
void Focalized_sessionStockCancelHandoff(void) {}
/* CLOSING's deadline (session_close.c): this check sees only that it is set once. */
void Focalized_sessionCloseStart(unsigned int start_ms)
{
    Focalized_sessionClose.deadline_ms = start_ms + FOCALIZED_CLOSE_LIMIT_MS;
}
void Focalized_sessionEntryClear(void) {}
void Focalized_sessionStockSaveSelection(void) {}
void Focalized_MenuObservation_clear(void) {}
void FM_FocalHost_warmAdopt(void) {}
void FM_FocalHost_changed(void) {}
void FM_FocalHost_redraw(void) {}
void FM_FocalHost_schedule(void) {}
static unsigned int wake_ms, wakes;
int FM_FocalHost_wakeAfter(unsigned int ms) { wake_ms = ms; ++wakes; return 0; }
static int runtime_error;
void FM_FocalHost_fail(int error) { runtime_error = error; }

/* The frame step's collaborators: which phase step ran, and the phase the
 * route's event was handed. */
static unsigned int closed_steps, opening_steps, open_frames, handoff_steps;
static int route_takes, route_phase = -1;
void Focalized_customWbTick(void) {}
void Focalized_networkOperationTick(void) {}
void Focalized_focusAreaTick(void) {}
void Focalized_sessionInputDrain(void) {}
void Focalized_sessionAppExited(enum Focalized_AppExit exit, const struct Focalized_MenuItem *item)
{ (void)exit; (void)item; }
void Focalized_sessionClosedStep(void) { ++closed_steps; }
enum FM_FocalStep Focalized_sessionOpeningStep(void) { ++opening_steps; return FM_FOCAL_IDLE; }
enum FM_FocalStep Focalized_sessionPrepareFrame(void) { ++open_frames; return FM_FOCAL_LAYOUT; }
void Focalized_sessionHandoffStep(void) { ++handoff_steps; }
void Focalized_sessionReturnStep(void) {}
void Focalized_sessionCloseStep(void) {}
int Focalized_openMenuEvent(enum Focalized_SessionState session)
{
    route_phase = (int)session;
    return route_takes && (session == FOCALIZED_SESSION_CLOSED || session == FOCALIZED_SESSION_OPEN);
}

static void check_frame_step(void)
{
    /* CLOSED takes a route in place of its step; without one it steps. */
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    route_takes = 1;
    assert(Focalized_sessionStep() == FM_FOCAL_IDLE);
    assert(route_phase == FOCALIZED_SESSION_CLOSED && closed_steps == 0);
    route_takes = 0;
    (void)Focalized_sessionStep();
    assert(closed_steps == 1);

    /* OPENING settles first: its step runs with a route waiting, and keeps
     * the wake armed for what is left of its limit. */
    menu_entry = 1;
    now_ms = 5000;
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING);
    assert(wake_ms == FOCALIZED_OPEN_LIMIT_MS);
    route_takes = 1;
    now_ms += 100;
    const unsigned int armed = wakes;
    (void)Focalized_sessionStep();
    assert(route_phase == FOCALIZED_SESSION_OPENING && opening_steps == 1);
    assert(wakes == armed + 1 && wake_ms == FOCALIZED_OPEN_LIMIT_MS - 100);
    /* At the limit the opening fails, and no step runs. */
    now_ms = 5000 + FOCALIZED_OPEN_LIMIT_MS;
    (void)Focalized_sessionStep();
    assert(runtime_error == FOCALIZED_SESSION_ERROR_OPEN_TIMEOUT && opening_steps == 1);
    runtime_error = 0;

    /* OPEN takes a route in place of its frame. */
    Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPEN);
    assert(Focalized_sessionStep() == FM_FOCAL_IDLE && open_frames == 0);
    route_takes = 0;
    assert(Focalized_sessionStep() == FM_FOCAL_LAYOUT && open_frames == 1);
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
    Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
    menus_dropped = 0;
    Focalized_sessionGo(FOCALIZED_HANDOVER_RELEASED);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    /* A completed close leaves the kept MENU to the closed step. */
    assert(menus_dropped == 0);

    /* A failed one drops it. */
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
    Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
    Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
    menus_dropped = 0;
    runtime_failed = 1;
    Focalized_sessionGo(FOCALIZED_HANDOVER_RELEASED);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED && menus_dropped == 1);
    runtime_failed = 0;
    menu_entry = 0;
}
unsigned int FM_FocalHost_timestampMs(void) { return now_ms; }
void FM_FocalHost_release(void) { ++releases; }
void FM_FocalHost_closing(void) { ++closings; }
void FM_FocalHost_touchClose(void) {}
void Focalized_sessionPlatformMenuSceneReleased(void) { ++scenes_released; }

int main(void)
{
    /* CLOSED: stock owns the keys and its scenes. */
    assert(!Focalized_sessionAppOpen() && !Focalized_sessionClaims(0));

    /* An illegal cause: the phase stays, the count and the log rise, and the
     * runtime fails at the next step (session_error) so recovery closes. */
    Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    assert(Focalized_handoverIllegalCount == 1 && illegal_logs == 1);
    assert(session_error == FOCALIZED_SESSION_ERROR_HANDOVER);
    session_error = 0;

    /* MENU: OPENING after a key owns the keys and the scenes. */
    menu_entry = 1;
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING);
    assert(Focalized_sessionAppOpen() && Focalized_sessionClaims(0));
    assert((Focalized_handoverStatus & 0xff) == FOCALIZED_SESSION_OPENING &&
           (Focalized_handoverStatus >> 8 & 0xff) == FOCALIZED_HANDOVER_ENTRY_KEY &&
           (Focalized_handoverStatus >> 16) == 7);
    /* A second entry while opening is illegal. */
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_KEY);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && Focalized_handoverIllegalCount == 2);
    session_error = 0;
    Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPEN && Focalized_sessionAppOpen());

    /* The app closes, retaining its frame: the keys are stock's at once, the
     * scenes stay Focal's until the frame goes. */
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RETAIN_FRAME;
    now_ms = 1000;
    const unsigned int recorded = phase_records;
    const unsigned int open = (unsigned int)Focalized_sessionPhase;
    Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    assert(!Focalized_sessionAppOpen() && Focalized_sessionClaims(0));
    assert(phase_records == recorded + 1 && phase_from == open &&
           phase_next == FOCALIZED_SESSION_CLOSING && phase_cause == FOCALIZED_HANDOVER_CLOSE);
    const unsigned int deadline = Focalized_sessionClose.deadline_ms, entered = closings;
    assert(deadline == 1000 + FOCALIZED_CLOSE_LIMIT_MS);
    /* More closes (half-presses, PLAY) while it closes: CLOSING's entry
     * work runs again for each, and its first deadline stands. */
    for (int press = 0; press < 10; ++press) {
        now_ms += 400;
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
    }
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    assert(Focalized_sessionClose.deadline_ms == deadline && closings == entered + 10);
    assert(!stays_logged && Focalized_handoverIllegalCount == 2);
    assert(phase_records == recorded + 11);
    /* A failure while closing is absorbed: no entry work, still the deadline. */
    Focalized_sessionGo(FOCALIZED_HANDOVER_RECOVER);
    assert(stays_logged == 1 && closings == entered + 10 &&
           Focalized_sessionClose.deadline_ms == deadline);
    /* A cause the phase stays for is no phase record. */
    assert(phase_records == recorded + 11);
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
    assert(!Focalized_sessionClaims(0));
    const unsigned int released = scenes_released;
    Focalized_sessionGo(FOCALIZED_HANDOVER_RELEASED);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    assert(!Focalized_sessionAppOpen() && !Focalized_sessionClaims(0));
    /* CLOSED gives stock's menu scenes back: stock draws a menu left open. */
    assert(scenes_released == released + 1);

    /* Over stock's Q, the takeover leaves the keys to stock until it shows. */
    menu_entry = 0;
    stock_screen = FOCALIZED_STOCK_Q;
    Focalized_sessionGo(FOCALIZED_HANDOVER_ENTRY_STOCK);
    assert(!Focalized_sessionAppOpen() && !Focalized_sessionClaims(0));
    Focalized_sessionGo(FOCALIZED_HANDOVER_ABANDONED);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED && Focalized_handoverIllegalCount == 2);
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    check_frame_step();
    assert(Focalized_handoverIllegalCount == 2);
    puts("session go: ok");
    return 0;
}
