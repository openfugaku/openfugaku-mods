/* The switch to a stock screen and the return from it. */
#include "session_internal.h"
#include "session_platform.h"
#include "fm_focal_host.h"
#include "fm_focal_host_touch.h"
#include "host_settings.h"
#include "fm_log.h"

/* HANDING_OFF: once GL is hidden and holds no key, the driver positions
 * stock at the row and opens its screen; stock owns it until it returns. */
void Focalized_sessionHandoffStep(void)
{
    enum Focalized_StockStatus result;
    if (Focalized_sessionStockHandingOff()) {
        result = Focalized_sessionStockReconcile();
    } else if (!FM_FocalHost_displayHidden() || FM_FocalHost_keysHeld()) {
        FM_FocalHost_schedule();
        return;
    } else {
        result = Focalized_sessionStockBeginHandoff();
        if (result == FOCALIZED_STOCK_WAITING) FM_FocalHost_schedule();
    }
    switch (result) {
    case FOCALIZED_STOCK_WAITING:
        break;
    case FOCALIZED_STOCK_RESUME:
        Focalized_sessionGo(FOCALIZED_HANDOVER_STOCK_RETURNED);
        break;
    case FOCALIZED_STOCK_CLOSED:
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
        break;
    case FOCALIZED_STOCK_ROOT_READY: /* The adapter consumes this internal result. */
    case FOCALIZED_STOCK_FAILED:
        FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_STOCK_HANDOFF);
        break;
    }
}

/* RETURNING: stock's cursor goes back to where GL left it, then GL shows
 * the menu again. Native ancestor and scene queues wake this step. */
void Focalized_sessionReturnStep(void)
{
    enum Focalized_StockStatus result = Focalized_sessionStockRestore();
    if (result == FOCALIZED_STOCK_WAITING) return;
    if (result != FOCALIZED_STOCK_RESUME) {
        FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_STOCK_RESTORE);
        return;
    }
    if (FM_FocalHost_displayHidden()) {
        session_error = FM_FocalHost_show();
        /* The output is changing: this step runs again. */
        if (session_error > 0) {
            session_error = 0;
            FM_FocalHost_schedule();
            return;
        }
        if (session_error) {
            FM_FocalHost_fail(session_error);
            return;
        }
        FM_FocalHost_requestFrame();
    }
    (void)FM_Log_write(Focalized_Resume, 0, FM_FocalHost_displayState(), 0, 0, 0);
    FM_FocalHost_touchOpen();
    Focalized_sessionGo(FOCALIZED_HANDOVER_SHOWN);
}
