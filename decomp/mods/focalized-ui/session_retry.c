#include "fm_focal_host.h"
#include "stock_screen.h"

extern int session_error;

static int screen_observed;
static enum Focalized_StockScreen previous_screen;

void Focalized_sessionRetryRuntime(void)
{
    FM_FocalHost_clearFailure();
    session_error = 0;
    FM_FocalHost_schedule();
}

void Focalized_sessionStockScreenChanged(enum Focalized_StockScreen screen,
                                         int failure_latched_before_step)
{
    int entered_shooting = screen_observed &&
        previous_screen != FOCALIZED_STOCK_SHOOTING && screen == FOCALIZED_STOCK_SHOOTING;
    screen_observed = 1;
    previous_screen = screen;
    if (entered_shooting && failure_latched_before_step && FM_FocalHost_failed() &&
        !FM_FocalHost_tearingDown()) Focalized_sessionRetryRuntime();
}
