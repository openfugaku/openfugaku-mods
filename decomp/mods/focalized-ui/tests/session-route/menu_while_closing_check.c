/* MENU pressed while the menu closes (session_close.c). Stock got that press and
 * opened its own menu beneath Focal's. The menu keeps it, once, and opens when
 * the close and the key's release are both done. A close that failed drops it. */
#define X70MOD_H
#include "fm_mod_declarations.h"
#define FM_LOG_H
#define FM_LOG_TEXT(text, value) ((void)0)
#include "../../session_lifecycle.c"
#include <assert.h>
#include <stdio.h>

enum { KEY_Q = 1, KEY_OK = 2, PRESS = 1, RELEASE = 2 };

enum Focalized_SessionState Focalized_sessionPhase;
struct Focalized_SessionClose Focalized_sessionClose;
unsigned int stock_screen_session;
unsigned int Focalized_inputKeysDropped;
static enum FM_FocalDisplayHold hold;
/* Stock starts its hold when it gets the press; the kept press never reaches it. */
static int hold_running;
static enum Focalized_InputFocus focus_now;
static enum Focalized_CustomWbView custom_wb;
enum Focalized_CustomWbView Focalized_customWbView(void) { return custom_wb; }
void Focalized_inputDropKey(unsigned int key) { (void)key; ++Focalized_inputKeysDropped; }
int Focalized_sessionStockActive(void) { return 0; }
int Focalized_sessionPlatformStockMenuClosing(void) { return 0; }
void Focalized_sessionRetireWarm(void) {}
int Focalized_sessionMounted(void) { return 1; }
FM_FocalMark FM_FocalHost_laidOutMark(void) { return 1; }
static unsigned int schedules;
void FM_FocalHost_schedule(void) { ++schedules; }
static unsigned int q_begins, menu_ends, presents;

static int failed;
int FM_FocalHost_failed(void) { return failed; }
FM_FocalMark FM_FocalHost_inputMark(void) { return 0; }
int FM_FocalHost_tearingDown(void) { return 0; }
int FM_FocalHost_contextUsable(void) { return 1; }
int FM_FocalHost_givenToStock(void) { return 0; }
enum FM_FocalDisplayHold FM_FocalDisplay_held(void) { return hold; }
void FM_FocalDisplay_hold(enum FM_FocalDisplayHold next) { hold = next; }
static int fujimod = 1;
int Focalized_fujimodStyle(void) { return fujimod; }
int Focalized_replacesStockMenu(void) { return fujimod; }
int FM_FocalDisplay_outputDrawn(void) { return 1; }
int Focalized_shootingLayerShown(void) { return 1; }
enum Focalized_InputFocus Focalized_sessionStockFocus(void) { return focus_now; }
struct FM_GLDisplay *FM_FocalRenderer_glDisplay(void) { return 0; }
enum FM_GLDisplayState FM_GLDisplay_state(const struct FM_GLDisplay *d) { (void)d; return FM_GL_RUNNING; }
enum FM_FocalDisplayState FM_FocalHost_displayState(void) { return FM_FOCAL_DISPLAY_RUNNING; }
int FM_GLDisplay_hidden(const struct FM_GLDisplay *d) { (void)d; return 0; }
/* GL is sized for the output. */
int FM_GLDisplay_matchOutput(struct FM_GLDisplay *d) { (void)d; return 0; }
void Focalized_stockClassify(struct Focalized_StockState *out)
{
    memset(out, 0, sizeof *out);
    out->screen = FOCALIZED_STOCK_SHOOTING;
}
void FM_FocalHost_touchOpen(void) {}
void Focalized_sessionStockRestoreSavedRow(void) {}
#include "../../session_handover.c"
/* The handover machine's real table; a cause it refuses fails the check. */
void Focalized_sessionGo(enum Focalized_HandoverCause cause)
{
    const int next = Focalized_handoverNext(Focalized_sessionPhase, cause);
    assert(next != FOCALIZED_HANDOVER_ILLEGAL);
    if (next == FOCALIZED_HANDOVER_STAY) return;
    Focalized_sessionPhase = (enum Focalized_SessionState)next;
}
void Focalized_sessionRetryRuntime(void) {}
void Focalized_sessionPlatformWithholdStockOutput(void) {}
const struct x70_menu_node *Focalized_sessionStockOpeningRoot(void) { return 0; }
int FM_FocalHost_warmAtStart(void) { return 1; }
int FM_FocalHost_mountWarm(void) { return 0; }
int FM_FocalHost_presentWarm(void) { ++presents; return 0; }
enum Focalized_QBegin Focalized_qSessionBegin(void) { ++q_begins; return FOCALIZED_Q_OPENED; }
int Focalized_directQOpen(void) { return 0; }
int Focalized_openFnHold(unsigned int event) { (void)event; return 0; }

/* MENU opens at its release, while stock's hold runs; Q at its press. */
int Focalized_inputEntersMenu(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return key == KEY_OK && phase == RELEASE && focus == FOCALIZED_INPUT_SHOOTING && hold_running;
}
int Focalized_inputPreparesMenu(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return key == KEY_OK && phase == PRESS && focus == FOCALIZED_INPUT_SHOOTING;
}
int Focalized_inputEntersQ(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return key == KEY_Q && phase == PRESS && focus == FOCALIZED_INPUT_SHOOTING;
}
int Focalized_inputIsQHold(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return 0;
}
unsigned int Focalized_inputKey(unsigned int key, unsigned int phase) { return key; }
int Focalized_inputIsRelease(unsigned int phase) { return phase == RELEASE; }
void Focalized_inputEndMenuHold(void) { if (hold_running) ++menu_ends; hold_running = 0; }

static void closing(void)
{
    Focalized_sessionPhase = FOCALIZED_SESSION_CLOSING;
    Focalized_sessionClose = (struct Focalized_SessionClose){
        .stock = FOCALIZED_CLOSE_STOCK, .frame = FOCALIZED_CLOSE_RELEASE_FRAME};
    focus_now = FOCALIZED_INPUT_SHOOTING;
    custom_wb = FOCALIZED_CWB_NONE;
    failed = session_error = hold_running = 0;
    fujimod = 1;
    menu_ends = Focalized_inputKeysDropped = schedules = 0;
    entry.registration = REGISTRATION_SETTLED;
    Focalized_sessionEntryClear();
    kept_menu.waiting = 0;
}

static void closed(void)
{
    Focalized_sessionPhase = FOCALIZED_SESSION_CLOSED;
    Focalized_sessionClosedStep();
}

int main(void)
{
    /* Pressed and released while closing. */
    closing();
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 1);
    assert(Focalized_sessionKeepMenu(KEY_OK, RELEASE) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSING);
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && entry_taken());
    assert(Focalized_sessionMenuEntry() == KEY_OK && !Focalized_inputKeysDropped);
    /* Once: the next close does not open it again. */
    Focalized_sessionEntryClear();
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);

    /* Two presses open one menu. */
    closing();
    for (int i = 0; i < 2; ++i) {
        assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 1);
        assert(Focalized_sessionKeepMenu(KEY_OK, RELEASE) == 1);
    }
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING);
    Focalized_sessionEntryClear();
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);

    /* Still held when the close is done: it opens at the release. */
    closing();
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 1);
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    assert(Focalized_sessionOpenMenu(KEY_OK, RELEASE) == 1 && schedules == 1);
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING);

    /* Stock had the press; the release that would open its menu is kept, and
     * stock's hold ends as its own release ends it. */
    closing();
    hold_running = 1;
    assert(Focalized_sessionKeepMenu(KEY_OK, RELEASE) == 1 && menu_ends == 1);
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING);

    /* The close failed after the press: dropped (session.c), and nothing opens. */
    closing();
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 1);
    assert(Focalized_sessionKeepMenu(KEY_OK, RELEASE) == 1);
    failed = 1;
    Focalized_sessionDropKeptMenu();
    assert(Focalized_inputKeysDropped == 1);
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);

    /* Pressed after the failure: no one gets it. */
    closing();
    failed = 1;
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 1 && Focalized_inputKeysDropped == 1);
    closed();
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);

    /* Other keys, stock's own style, a stock screen that stays and a CUSTOM
     * WB measurement keep their key. */
    closing();
    assert(Focalized_sessionKeepMenu(KEY_Q, PRESS) == 0);
    fujimod = 0;
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 0);
    closing();
    custom_wb = FOCALIZED_CWB_WAIT;
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 0);
    closing();
    Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    focus_now = FOCALIZED_INPUT_PLAYBACK;
    assert(Focalized_sessionKeepMenu(KEY_OK, PRESS) == 0);
    puts("MENU while closing: kept once, opened after the close, dropped by a failed one");
    return 0;
}
