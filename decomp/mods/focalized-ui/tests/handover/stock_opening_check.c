/* The screen stock opens by request, stepped as the camera steps it when
 * stock sends nothing more: only the runtime's wake runs the session. Every
 * step that still waits leaves that wake armed, and the wait ends at its
 * limit whichever stage stock stalls in: on the way to the request's
 * display, or after accepting the request. A held key and a mode change do
 * not use the limit up. */
#define X70MOD_H
#include "fm_mod_declarations.h"
#include "../../session_stock_opening.c"
#include <assert.h>
#include <stdio.h>

struct Focalized_SessionClose Focalized_sessionClose;
unsigned int stock_screen_session;

static unsigned int now_ms;
/* The runtime's one wake: armed, and due after wake_ms. */
static unsigned int wake_armed, wake_ms;
static int runtime_error;
static unsigned int releases;
unsigned int FM_FocalHost_timestampMs(void) { return now_ms; }
int FM_FocalHost_wakeAfter(unsigned int ms) { wake_armed = 1; wake_ms = ms; return 0; }
void FM_FocalHost_fail(int error) { if (!runtime_error) runtime_error = error; }
void FM_FocalHost_release(void) { ++releases; }

static enum Focalized_StockScreen stock_screen;
void Focalized_stockClassify(struct Focalized_StockState *out)
{
    *out = (struct Focalized_StockState){.mode = FOCALIZED_STOCK_MODE_RECORD, .screen = stock_screen};
}
static int following, returning;
int Focalized_sessionStockFollowRoot(int start) { (void)start; return following; }
int Focalized_sessionStockReturnOwnScreen(void) { return returning; }
static enum Focalized_StockSource source;
static unsigned int source_asked;
enum Focalized_StockSource Focalized_sessionStockSource(enum Focalized_DirectOpening opening,
                                                        const struct Focalized_StockState *state)
{
    (void)opening;
    (void)state;
    ++source_asked;
    return source;
}
static unsigned int requests;
static int request_answer = FOCALIZED_DIRECT_DONE;
int Focalized_directOpen(enum Focalized_DirectOpening opening)
{
    (void)opening;
    ++requests;
    return request_answer;
}

/* The session's step with no event from stock: the wake must be armed, and
 * the step runs when it is due. */
static enum Focalized_StockStatus step_on_wake(void)
{
    assert(wake_armed);
    wake_armed = 0;
    now_ms += wake_ms;
    return Focalized_stockOpeningStep();
}

/* Steps on the wake alone until the opening stops waiting; the time it took. */
static unsigned int wait_out(enum Focalized_StockStatus *status)
{
    const unsigned int start = now_ms;
    unsigned int steps = 0;
    do {
        *status = step_on_wake();
        assert(++steps < 100);
    } while (*status == FOCALIZED_STOCK_WAITING);
    return now_ms - start;
}

static void start(void)
{
    wake_armed = 0;
    runtime_error = 0;
    requests = 0;
    following = returning = 0;
    request_answer = FOCALIZED_DIRECT_DONE;
    stock_screen = FOCALIZED_STOCK_MENU;
    source = FOCALIZED_STOCK_SOURCE_COMING;
    Focalized_stockOpeningStart(FOCALIZED_DIRECT_OPENING_FOCUS_AREA);
    assert(Focalized_stockOpeningPending());
}

int main(void)
{
    enum Focalized_StockStatus status;
    now_ms = 1000;

    /* Stock never comes to the request's display and sends nothing: the
     * first step waits with the wake armed, and the wake alone ends the wait
     * at the limit. The request was never made. */
    start();
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_WAITING);
    assert(wait_out(&status) == FOCALIZED_CLOSE_LIMIT_MS && status == FOCALIZED_STOCK_FAILED);
    assert(!requests && Focalized_stockOpeningPending());

    /* Another wake replaced the session's before the limit: the step it
     * causes arms the session's again for what is left. */
    start();
    now_ms += 500;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_WAITING);
    assert(wake_armed && wake_ms == FOCALIZED_CLOSE_LIMIT_MS - 500);
    assert(wait_out(&status) == FOCALIZED_CLOSE_LIMIT_MS - 500 && status == FOCALIZED_STOCK_FAILED);

    /* A key held past the limit is the person's time: each wake finds the
     * opening still waiting. Released, stock has the whole limit. */
    start();
    source = FOCALIZED_STOCK_SOURCE_PAUSED;
    for (unsigned int wake = 0; wake < 4; ++wake) assert(step_on_wake() == FOCALIZED_STOCK_WAITING);
    source = FOCALIZED_STOCK_SOURCE_COMING;
    assert(wait_out(&status) == FOCALIZED_CLOSE_LIMIT_MS && status == FOCALIZED_STOCK_FAILED);

    /* A mode change first: it ticks and ends by its own limit, and stock's
     * way to the display has the whole limit after it. */
    start();
    following = 1;
    source_asked = 0;
    for (unsigned int tick = 0; tick < 300; ++tick) {
        now_ms += 10;
        assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_WAITING);
    }
    assert(!source_asked);
    following = 0;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_WAITING && source_asked == 1);
    assert(wait_out(&status) == FOCALIZED_CLOSE_LIMIT_MS && status == FOCALIZED_STOCK_FAILED);

    /* The platform cannot close stock's menu: the opening fails at once. */
    start();
    source = FOCALIZED_STOCK_SOURCE_FAILED;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_FAILED && !requests);

    /* Stock reaches the display late, within the limit: the request is made
     * once, and stock has the request's own limit to show its screen. Still
     * on the shooting display at that limit, the runtime fails. */
    start();
    assert(step_on_wake() == FOCALIZED_STOCK_FAILED);
    start();
    now_ms += FOCALIZED_CLOSE_LIMIT_MS - 1;
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    source = FOCALIZED_STOCK_SOURCE_READY;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_WAITING);
    assert(requests == 1 && !Focalized_stockOpeningPending());
    assert(wait_out(&status) == FOCALIZED_STOCK_OPENING_LIMIT_MS && status == FOCALIZED_STOCK_FAILED);
    assert(runtime_error == FOCALIZED_SESSION_ERROR_STOCK_SCREEN_MISSING && requests == 1);

    /* Stock shows the screen: the session closes behind it. */
    start();
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    source = FOCALIZED_STOCK_SOURCE_READY;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_WAITING && wake_armed);
    now_ms += 300;
    stock_screen = FOCALIZED_STOCK_OTHER;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_CLOSED && !runtime_error);

    /* Stock declines the request: the session returns to the camera display. */
    start();
    stock_screen = FOCALIZED_STOCK_SHOOTING;
    source = FOCALIZED_STOCK_SOURCE_READY;
    request_answer = 0;
    assert(Focalized_stockOpeningStep() == FOCALIZED_STOCK_CLOSED);
    assert(requests == 1 && !Focalized_stockOpeningPending() && !runtime_error);

    /* The wait itself, as stock's menu opening uses it: armed while it
     * waits, started again while the person holds a key, FAILED at the limit. */
    wake_armed = 0;
    Focalized_stockWaitStart(FOCALIZED_STOCK_OPENING_LIMIT_MS);
    assert(wake_armed && wake_ms == FOCALIZED_STOCK_OPENING_LIMIT_MS);
    wake_armed = 0;
    now_ms += FOCALIZED_STOCK_OPENING_LIMIT_MS - 1;
    assert(Focalized_stockWaitStep(1) == FOCALIZED_STOCK_WAITING);
    assert(wake_armed && wake_ms == FOCALIZED_STOCK_OPENING_LIMIT_MS);
    wake_armed = 0;
    now_ms += FOCALIZED_STOCK_OPENING_LIMIT_MS - 1;
    assert(Focalized_stockWaitStep(0) == FOCALIZED_STOCK_WAITING && wake_armed && wake_ms == 1);
    now_ms += 1;
    assert(Focalized_stockWaitStep(0) == FOCALIZED_STOCK_FAILED);

    puts("stock opening check ok");
    return 0;
}
