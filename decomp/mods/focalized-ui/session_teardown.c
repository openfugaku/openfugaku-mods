/* Runtime TEARDOWN of an open menu (decomp/mods/README.md, "Teardown").
 * The host holds TEARDOWN until the session has closed the app and the
 * stock menu beneath it; then it releases GL. */
#include "session_internal.h"
#include "session_platform.h"
#include "StockDisplay.h"

/* Frame step: one step toward closed. */
int Focalized_sessionStop(void)
{
    Focalized_stockDisplayRelease();
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSED && !Focalized_sessionStockActive()) return 1;
    /* Runtime removal must close even a stock context preserved on failure. */
    if (Focalized_sessionClose.stock == FOCALIZED_CLOSE_LEAVE_STOCK)
        Focalized_sessionClose.stock = FOCALIZED_CLOSE_STOCK;
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSING) {
        Focalized_sessionCloseStep();
    } else {
        /* Stock's menu is still open beneath a closed app, or a switch to
         * stock is under way: close it from where stock is. */
        Focalized_sessionStockCancelHandoff();
        Focalized_sessionGo(FOCALIZED_HANDOVER_RECOVER);
    }
    return 0;
}
