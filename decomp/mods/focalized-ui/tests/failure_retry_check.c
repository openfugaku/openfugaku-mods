#include "fm_focal_host.h"
#include "stock_screen.h"
#include <assert.h>
#include <stdio.h>

void Focalized_sessionStockScreenChanged(enum Focalized_StockScreen screen,
                                         int failure_latched_before_step);

int session_error;
static int failed, tearing_down, display_open, display_hidden, runtime_work_pending;
static unsigned int clears, schedules, opens;

int FM_FocalHost_failed(void) { return failed; }
int FM_FocalHost_tearingDown(void) { return tearing_down; }
void FM_FocalHost_clearFailure(void) { ++clears; failed = 0; }
void FM_FocalHost_schedule(void) { ++schedules; runtime_work_pending = 1; }

static void run_runtime_work(void)
{
    if (!runtime_work_pending) return;
    runtime_work_pending = 0;
    if (!failed && !display_open) {
        ++opens;
        display_open = 1;
        display_hidden = 1;
    }
}

int main(void)
{
    opens = 1;
    display_open = 1;
    Focalized_sessionStockScreenChanged(FOCALIZED_STOCK_SHOOTING, 0);

    /* A failure on this step is not retried until stock has left and returned. */
    failed = 1;
    session_error = -1;
    display_open = 0;
    Focalized_sessionStockScreenChanged(FOCALIZED_STOCK_SHOOTING, 0);
    run_runtime_work();
    assert(failed && clears == 0 && schedules == 0 && opens == 1);

    Focalized_sessionStockScreenChanged(FOCALIZED_STOCK_PLAYBACK, 1);
    run_runtime_work();
    assert(failed && clears == 0 && schedules == 0 && opens == 1);

    Focalized_sessionStockScreenChanged(FOCALIZED_STOCK_SHOOTING, 1);
    assert(!failed && session_error == 0 && clears == 1 && schedules == 1);
    assert(opens == 1 && !display_hidden);
    run_runtime_work();
    assert(opens == 2 && display_open && display_hidden);

    Focalized_sessionStockScreenChanged(FOCALIZED_STOCK_SHOOTING, 0);
    run_runtime_work();
    assert(clears == 1 && schedules == 1 && opens == 2 && display_hidden);
    puts("failure retry: one hidden reopen after leaving and re-entering shooting");
    return 0;
}
