/* The session's wait on stock, and the screen stock opens by request. */
#include "session_stock_opening.h"
#include "session_internal.h"
#include "fm_focal_host.h"

/* The one wait under way, and the opening it may be for. */
static struct {
    unsigned int due_ms, limit_ms;
    enum Focalized_DirectOpening request; /* NONE once made */
    /* The last step waited on a mode change, which keeps its own limit. */
    unsigned char followed;
} stock_wait;

void Focalized_stockWaitStart(unsigned int limit_ms)
{
    stock_wait.limit_ms = limit_ms;
    stock_wait.due_ms = FM_FocalHost_timestampMs() + limit_ms;
    if (FM_FocalHost_wakeAfter(limit_ms) < 0) {}
}

int Focalized_stockWaitOver(void)
{
    const int left = (int)(stock_wait.due_ms - FM_FocalHost_timestampMs());
    if (left <= 0) return 1;
    if (FM_FocalHost_wakeAfter((unsigned int)left) < 0) {}
    return 0;
}

enum Focalized_StockStatus Focalized_stockWaitStep(int paused)
{
    if (paused) {
        Focalized_stockWaitStart(stock_wait.limit_ms);
        return FOCALIZED_STOCK_WAITING;
    }
    return Focalized_stockWaitOver() ? FOCALIZED_STOCK_FAILED : FOCALIZED_STOCK_WAITING;
}

/* Stock closes its menu on the way to the request's display, as it does for
 * a closing session: one such step's limit. */
enum { STOCK_SOURCE_LIMIT_MS = FOCALIZED_CLOSE_LIMIT_MS };

void Focalized_stockOpeningStart(enum Focalized_DirectOpening opening)
{
    stock_wait.request = opening;
    stock_wait.followed = 0;
    Focalized_stockWaitStart(STOCK_SOURCE_LIMIT_MS);
}

int Focalized_stockOpeningPending(void)
{
    return stock_wait.request != FOCALIZED_DIRECT_OPENING_NONE;
}

enum Focalized_StockStatus Focalized_stockOpeningStep(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (stock_wait.request != FOCALIZED_DIRECT_OPENING_NONE) {
        const enum Focalized_DirectOpening opening = stock_wait.request;
        const int from_setup = Focalized_directPcSetup(opening);
        /* The mode change ticks and ends by its own limit. */
        if (Focalized_sessionStockFollowRoot(0) ||
            (!from_setup && Focalized_sessionStockReturnOwnScreen())) {
            stock_wait.followed = 1;
            return FOCALIZED_STOCK_WAITING;
        }
        if (stock_wait.followed) {
            stock_wait.followed = 0;
            Focalized_stockWaitStart(STOCK_SOURCE_LIMIT_MS);
        }
        /* Wait for the operation's source display after any mode or menu
         * transition has finished. */
        switch (Focalized_sessionStockSource(opening, &state)) {
        case FOCALIZED_STOCK_SOURCE_READY:
            break;
        case FOCALIZED_STOCK_SOURCE_COMING:
            return Focalized_stockWaitStep(0);
        case FOCALIZED_STOCK_SOURCE_PAUSED:
            return Focalized_stockWaitStep(1);
        case FOCALIZED_STOCK_SOURCE_FAILED:
        default:
            return FOCALIZED_STOCK_FAILED;
        }
        stock_wait.request = FOCALIZED_DIRECT_OPENING_NONE;
        /* On a refusal the session returns to the camera display. */
        if (Focalized_directOpen(opening) != FOCALIZED_DIRECT_DONE) return FOCALIZED_STOCK_CLOSED;
        if (opening == FOCALIZED_DIRECT_OPENING_WIRELESS || from_setup) {
            /* The accepted wireless operation owns the next mode change. */
            if (from_setup) {
                stock_screen_session = 0;
                Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
            }
            Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
            FM_FocalHost_release();
            return FOCALIZED_STOCK_CLOSED;
        }
        Focalized_stockWaitStart(FOCALIZED_STOCK_OPENING_LIMIT_MS);
    }
    if (state.screen != FOCALIZED_STOCK_SHOOTING) return FOCALIZED_STOCK_CLOSED;
    if (Focalized_stockWaitOver()) {
        FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_STOCK_SCREEN_MISSING);
        return FOCALIZED_STOCK_FAILED;
    }
    return FOCALIZED_STOCK_WAITING;
}
