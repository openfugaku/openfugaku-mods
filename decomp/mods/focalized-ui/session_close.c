/* Retire GL ownership and finish closing the stock menu. */
#include "session_internal.h"
#include "session_platform.h"
#include "custom_wb.h"
#include "fm_focal_host.h"
#include "host_settings.h"
#include "shooting_layer.h"
#include "fm_log.h"
#include <stdint.h>

unsigned int stock_screen_session;

static int shooting_layer_will_show(void)
{
    struct Focalized_StockState stock;
    if (!Focalized_shootingLayerShown()) return 0;
    Focalized_stockClassify(&stock);
    return stock.screen == FOCALIZED_STOCK_SHOOTING;
}

/* On a Focal-owned display, leave the native menu cursor closed on fault.
 * A borrowed stock menu still needs its selected row restored. */
void Focalized_sessionRecover(int error)
{
    session_error = error;
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RELEASE_FRAME;
    if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSING) {
        FM_FocalHost_schedule();
        return;
    }
    if (stock_screen_session) {
        Focalized_sessionStockSaveSelection();
        Focalized_sessionStockCancelHandoff();
    } else {
        unsigned int tab_rail;
        const struct Focalized_MenuItem *selection = Focalized_sessionRecoverySelection(&tab_rail);
        Focalized_sessionStockRecoveryBegin(selection, tab_rail);
        Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    }
    Focalized_sessionGo(FOCALIZED_HANDOVER_RECOVER);
}

void Focalized_sessionCloseStart(unsigned int now_ms)
{
    Focalized_sessionClose.deadline_ms = now_ms + FOCALIZED_CLOSE_LIMIT_MS;
    Focalized_sessionClose.limit_ms = now_ms + FOCALIZED_CLOSE_TOTAL_LIMIT_MS;
    Focalized_sessionClose.progress = Focalized_sessionStockProgress();
}

/* Each step stock takes restarts the deadline, up to the total limit. */
static int close_expired(struct Focalized_SessionClose *close)
{
    const unsigned int now = FM_FocalHost_timestampMs();
    const unsigned int progress = Focalized_sessionStockProgress();
    if (progress != close->progress) {
        close->progress = progress;
        close->deadline_ms = now + FOCALIZED_CLOSE_LIMIT_MS;
        if ((int)(close->deadline_ms - close->limit_ms) > 0) close->deadline_ms = close->limit_ms;
    }
    return (int)(now - close->deadline_ms) >= 0;
}

void Focalized_sessionCloseStep(void)
{
    struct Focalized_SessionClose *close = &Focalized_sessionClose;
    const int expired = close_expired(close);
    /* A CUSTOM WB measurement closes in stock first; its tick asks for the
     * next step. */
    if (!expired && Focalized_customWbActive()) return;
    /* Stock stopped moving: what stock shows stays, and Focal's frame goes. */
    if (expired) close->stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    if (expired && !FM_FocalHost_failed()) {
        /* What the close waited for: stock's scene, and the menu node its
         * cursor is at. */
        struct Focalized_StockState stock;
        Focalized_stockClassify(&stock);
        FM_LOG_TEXT("FUI close stopped at scene", stock.identity);
        FM_LOG_TEXT("FUI close stopped at node", (unsigned int)(uintptr_t)Focalized_sessionStockNode());
        FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_CLOSE_TIMEOUT);
        FM_FocalHost_release();
    }
    /* Complete any pending native mode change before releasing the menu. */
    if (!expired && (Focalized_sessionStockFollowRoot(0) || Focalized_sessionStockReturnOwnScreen()))
        return;
    if (!expired && close->stock != FOCALIZED_CLOSE_LEAVE_STOCK &&
        Focalized_sessionStockMenuOpening() == FOCALIZED_STOCK_WAITING) {
        FM_FocalHost_schedule();
        return;
    }
    if (!expired && Focalized_sessionStockRecoveryStep() == FOCALIZED_STOCK_WAITING) {
        FM_FocalHost_schedule();
        return;
    }
    if (close->stock == FOCALIZED_CLOSE_STOCK && !FM_FocalHost_keysHeld() &&
        Focalized_sessionStockActive() && Focalized_sessionStockClose() == FOCALIZED_STOCK_RESUME)
        close->stock = FOCALIZED_CLOSE_STOCK_SENT;
    int stock_settled = !Focalized_sessionStockActive() &&
        Focalized_sessionStockSettledOnOwnScreen();
    int keep_shooting_layer = stock_settled && shooting_layer_will_show();
    /* A closing app keeps its frame until stock is back on its own display:
     * stock retires the menu cursor and reports the shooting display before
     * its scene leaves RECMENU, and releasing in that gap let stock paint
     * its own shooting menu over the menu the user had just left. */
    if (FM_FocalHost_failed() || stock_settled) close->frame = FOCALIZED_CLOSE_RELEASE_FRAME;
    if (!FM_FocalHost_failed() && stock_settled && !keep_shooting_layer &&
        !FM_FocalHost_displayHidden()) FM_FocalHost_release();
    if (FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_FAILED) FM_FocalHost_close();
    int display_ready = expired || (FM_FocalHost_failed() ?
        FM_FocalHost_displayReleased() :
        (FM_FocalHost_displayHidden() ||
         keep_shooting_layer));
    if (display_ready &&
        (close->stock == FOCALIZED_CLOSE_LEAVE_STOCK || !Focalized_sessionStockActive())) {
        Focalized_sessionMenuLeftOnPanel();
        Focalized_sessionGo(FOCALIZED_HANDOVER_RELEASED);
    } else {
        FM_FocalHost_schedule();
    }
}
