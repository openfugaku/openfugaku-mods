/* The session's wait on stock, and the screen stock opens by request
 * (HANDING_OFF's STOCK_OPENING). */
#ifndef FOCALIZED_SESSION_STOCK_OPENING_H
#define FOCALIZED_SESSION_STOCK_OPENING_H

#include "session_platform.h"

/* The session's one wait on stock: the mode change it follows, the screen
 * stock opens by request or stock's menu opening. A handoff during a mode
 * change carries the wait into the menu's opening. Stock's scenes and frames
 * step the session while it waits, as do the driver's processed keys and the
 * person's releases; the runtime's wake at the limit steps it when none of
 * them arrives, so every step that still waits ends in one of the calls
 * below, which keep that wake armed. */
void Focalized_stockWaitStart(unsigned int limit_ms);
/* 1 once the limit has passed; before then the wake stays armed for it, as
 * another wake may have replaced it. */
int Focalized_stockWaitOver(void);
/* The result of a step that still waits: WAITING with the wake armed, FAILED
 * at the limit. `paused` starts the limit again: the step waits on the person
 * (a held key) or on work stock finishes in its own time, not on stock's
 * answer. */
enum Focalized_StockStatus Focalized_stockWaitStep(int paused);

/* Stock shows the grid within the 800 ms the emulator check waits after the
 * request (tests/test_stock_focus_area_direct.py). Still on the shooting
 * display two seconds after accepting it, stock has dropped the request. */
enum { FOCALIZED_STOCK_OPENING_LIMIT_MS = 2000 };

/* A row asked stock for `opening`: the wait begins here, before stock is on
 * the display the request starts from. */
void Focalized_stockOpeningStart(enum Focalized_DirectOpening opening);
/* The request is still to be made. */
int Focalized_stockOpeningPending(void);
/* GL keeps its last frame while stock comes to the request's display, the
 * request is made there, and stock's screen replaces that display: CLOSED
 * once it shows or stock declines, FAILED when stock does not come to the
 * display, or accepts and never shows the screen. */
enum Focalized_StockStatus Focalized_stockOpeningStep(void);

/* Where stock is on its way to the display a request starts from. */
enum Focalized_StockSource {
    FOCALIZED_STOCK_SOURCE_READY,
    /* Stock is closing its menu or changing display. */
    FOCALIZED_STOCK_SOURCE_COMING,
    /* The person holds a key, or stock takes no keys until its own work is
     * done: stock's menu closes after that. */
    FOCALIZED_STOCK_SOURCE_PAUSED,
    FOCALIZED_STOCK_SOURCE_FAILED,
};
/* The platform's part: close stock's menu when it can be closed, and report
 * how far stock is. */
enum Focalized_StockSource Focalized_sessionStockSource(enum Focalized_DirectOpening opening,
                                                        const struct Focalized_StockState *state);

#endif
