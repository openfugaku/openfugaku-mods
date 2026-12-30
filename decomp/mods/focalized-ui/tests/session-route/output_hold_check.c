/* MENU and Q at a switch between the LCD and the viewfinder (P0-5b). They
 * open the session at once, also while the old output is off and the new one
 * not yet on (FM_FOCAL_DISPLAY_HELD): the X-E2S camera run of 2026-12-13 lost
 * every MENU and Q pressed 100-300 ms after the switch to the viewfinder while
 * they dropped there. Only the warm page waits for the new output. Once the
 * switch is done they free a hold that waits for stock's next frame. */
#define X70MOD_H
#include "fm_mod_declarations.h"
#define FM_LOG_H
#define FM_LOG_TEXT(text, value) ((void)0)
#include "x70_menu.h"
#include "../../session_lifecycle.c"
#include <assert.h>
#include <stdio.h>

enum { KEY_Q = 1, KEY_OK = 2, PRESS = 1, RELEASE = 2 };

enum Focalized_SessionState Focalized_sessionPhase;
struct Focalized_SessionClose Focalized_sessionClose;
unsigned int stock_screen_session;
unsigned int Focalized_inputKeysDropped;
static enum FM_FocalDisplayHold hold;
static struct x70_menu_node native_root;
static unsigned int q_begins, menu_ends, presents;

int FM_FocalHost_failed(void) { return 0; }
void FM_FocalHost_schedule(void) {}
FM_FocalMark FM_FocalHost_inputMark(void) { return 0; }
int FM_FocalHost_tearingDown(void) { return 0; }
int FM_FocalHost_contextUsable(void) { return 1; }
int FM_FocalHost_givenToStock(void) { return 0; }
enum FM_FocalDisplayHold FM_FocalDisplay_held(void) { return hold; }
void FM_FocalDisplay_hold(enum FM_FocalDisplayHold next) { hold = next; }
int Focalized_fujimodStyle(void) { return 1; }
int Focalized_replacesStockMenu(void) { return 1; }
int Focalized_shootingLayerShown(void) { return 1; }
enum Focalized_InputFocus Focalized_sessionStockFocus(void) { return FOCALIZED_INPUT_SHOOTING; }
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
const struct x70_menu_node *Focalized_sessionStockOpeningRoot(void) { return &native_root; }
int FM_FocalHost_warmAtStart(void) { return entry.model.root != 0; }
int FM_FocalHost_mountWarm(void) { assert(!Focalized_sessionRegistered()); return 1; }
int FM_FocalHost_presentWarm(void) { ++presents; return 0; }
enum Focalized_QBegin Focalized_qSessionBegin(void)
{
    if (!Focalized_sessionRegistered()) return FOCALIZED_Q_DEFERRED;
    ++q_begins;
    return FOCALIZED_Q_OPENED;
}
int Focalized_directQOpen(void) { return 0; }
int Focalized_openFnHold(unsigned int event) { (void)event; return 0; }

/* MENU opens at its release, while stock's hold runs; Q at its press. */
int Focalized_inputEntersMenu(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus)
{
    return key == KEY_OK && phase == RELEASE && focus == FOCALIZED_INPUT_SHOOTING;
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
void Focalized_inputEndMenuHold(void) { ++menu_ends; }

/* The key's result, from a closed session with the output in `state`. */
static int press(unsigned int key, unsigned int phase, enum FM_FocalDisplayHold state)
{
    Focalized_sessionPhase = FOCALIZED_SESSION_CLOSED;
    session_error = 0;
    hold = state;
    return Focalized_sessionOpenMenu(key, phase);
}

int main(void)
{
    /* Before registration, take MENU without presenting an unbound page. */
    assert(press(KEY_OK, RELEASE, FM_FOCAL_DISPLAY_FREE) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && menu_ends == 1);
    assert(presents == 0 && !entry.model.root);

    /* Take an early Q press without opening the native transaction. */
    assert(press(KEY_Q, PRESS, FM_FOCAL_DISPLAY_FREE) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && !q_begins);
    assert(Focalized_sessionOpeningQuickMenu() && entry.request.quick_menu == FOCALIZED_Q_DEFERRED);
    Focalized_sessionEntryClear();

    /* A switch can delay a warm page even after registration. */
    entry.registration = REGISTRATION_SETTLED;
    entry.model.root = &native_root;
    /* Mid-switch: the session opens; its page waits for the new output, and
     * the hold stays until the switch is done. */
    assert(press(KEY_Q, PRESS, FM_FOCAL_DISPLAY_HELD) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && q_begins == 1);
    assert(hold == FM_FOCAL_DISPLAY_HELD);
    assert(press(KEY_OK, RELEASE, FM_FOCAL_DISPLAY_HELD) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && menu_ends == 2);
    assert(hold == FM_FOCAL_DISPLAY_HELD && presents == 0);
    /* Neither key is dropped. */
    assert(Focalized_inputKeysDropped == 0);

    /* The new output is on, waiting for stock's next frame: Q and MENU open
     * and are its first picture. */
    assert(press(KEY_Q, PRESS, FM_FOCAL_DISPLAY_HELD_TO_FRAME) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && q_begins == 2);
    assert(hold == FM_FOCAL_DISPLAY_FREE);
    assert(press(KEY_OK, RELEASE, FM_FOCAL_DISPLAY_HELD_TO_FRAME) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && hold == FM_FOCAL_DISPLAY_FREE);
    assert(presents == 1);

    /* Settled output. */
    assert(press(KEY_Q, PRESS, FM_FOCAL_DISPLAY_FREE) == 1);
    assert(Focalized_sessionPhase == FOCALIZED_SESSION_OPENING && q_begins == 3);
    assert(Focalized_inputKeysDropped == 0);
    puts("output switch: MENU and Q open mid-switch; their page waits for the new output");
    return 0;
}
