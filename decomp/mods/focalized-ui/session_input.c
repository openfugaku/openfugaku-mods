/* Close requests and what follows a key the toolkit answered. Which keys
 * the open app takes is the toolkit's answer (root.c); the host keeps each
 * key's side (host.c). */
#include "session_internal.h"
#include "session_platform.h"
#include "host_settings.h"

X70_SHARED static volatile unsigned int input_close_pending;

void Focalized_sessionRequestClose(int preserve_stock)
{
    if (preserve_stock) {
        Focalized_sessionStockKeepSelection();
        Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
    }
    __sync_lock_test_and_set(&input_close_pending, 1);
    FM_FocalHost_schedule();
}

/* S1, or a row's x70_menu_close, closes C_MENU itself: GL keeps its frame
 * until stock has left the menu. A second BACK can race C_S1's transition. */
void Focalized_sessionFollowStockClose(void)
{
    Focalized_sessionClose.frame = FOCALIZED_CLOSE_RETAIN_FRAME;
    Focalized_sessionRequestClose(1);
}

void Focalized_sessionAppExited(enum Focalized_AppExit exit,
                                const struct Focalized_MenuItem *item)
{
    switch (exit) {
    case FOCALIZED_APP_STAYS: break;
    case FOCALIZED_APP_EXIT_STOCK_CLOSES:
        Focalized_sessionFollowStockClose();
        break;
    case FOCALIZED_APP_EXIT_PLAYBACK:
        /* The original physical key belongs to stock. Retire GL without
         * sending BACK into the playback controller it is opening. */
        Focalized_sessionClose.stock = FOCALIZED_CLOSE_LEAVE_STOCK;
        Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
        break;
    case FOCALIZED_APP_EXIT_DISMISS:
        Focalized_sessionClose.frame = FOCALIZED_CLOSE_RETAIN_FRAME;
        Focalized_sessionGo(Focalized_sessionStockHandingOff() ?
            FOCALIZED_HANDOVER_TO_STOCK_SCREEN : FOCALIZED_HANDOVER_CLOSE);
        break;
    case FOCALIZED_APP_EXIT_HANDOFF:
        if (!item) return;
        Focalized_sessionStockHandoff(item);
        Focalized_sessionGo(FOCALIZED_HANDOVER_TO_STOCK_SCREEN);
        break;
    }
}

void Focalized_sessionInputDrain(void)
{
    if (__sync_lock_test_and_set(&input_close_pending, 0)) {
        Focalized_sessionStockCancelHandoff();
        if (READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED)
            Focalized_sessionGo(FOCALIZED_HANDOVER_CLOSE);
    }
}
