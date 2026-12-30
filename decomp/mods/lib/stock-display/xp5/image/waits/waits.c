/* Whether a task of stock's is waiting for the composition under way.
 *
 * Stock allows one composition request at a time, marked in one word
 * (STOCK_COMPOSE_BUSY_WORD of stock-display/xp5/image). Four routines of
 * stock's wait for that word to clear, each in the same loop: look, sleep
 * three ticks of the kernel, look again, for as long as it takes. Two are
 * in the UI library (its composition request and its wait before it
 * changes an item), two in the main image (another request and the end of
 * a mode's display). They run on stock's tasks of lower urgency than the
 * UI task, and they look only when their sleep ends.
 *
 * A mod that asks for the next composition as soon as the last one is done
 * sets the word again before any of those loops has looked: the UI task
 * wakes at the same tick and runs first. The waiting task then never gets
 * through, and what stock wanted to do (change the output, end its
 * shooting screen for a power off) never happens. Leaving stock a fixed
 * pause after every composition would cost that pause on every frame.
 *
 * This part counts instead. Each of the four sleeps is called through a
 * thunk (arch/) that adds one to FM_StockDisplayXp5_busyWaits. A change of
 * the count means a task of stock's went to sleep waiting, and it will
 * look again WAIT_TICKS later: until that look is over, the answer here is
 * 1 and the mod's request (FM_StockDisplay_imagesComposeIfFree) does not
 * ask. A task that finds the word still set sleeps again, which counts
 * again. With no task of stock's waiting, nothing is held back. */
#include <stdint.h>
#include "x70_timer_clock.h"

enum {
    WAIT_TICKS = 3, /* what each of stock's loops sleeps */
    TICK_MS = 10,   /* the kernel's tick */
    /* A sleep noticed now began at most now and ends WAIT_TICKS later; the
     * look after it may come in the same tick as a look of ours. */
    HOLD_MS = (WAIT_TICKS + 1) * TICK_MS,
};

/* Sleeps of stock's waits, counted by the thunks on stock's tasks. */
volatile uint32_t FM_StockDisplayXp5_busyWaits;

/* For checks and emulator runs: the count last seen, the kernel's
 * milliseconds when it changed, 1 while that sleep may not be over, and
 * the answers given. */
struct FM_StockDisplayXp5Waits {
    uint32_t seen, seen_ms, holding;
    uint32_t held, free;
};
struct FM_StockDisplayXp5Waits FM_StockDisplayXp5_waits;

/* 1 while a task of stock's may be asleep waiting for the composition
 * under way. Only on stock's display task. */
int FM_StockDisplayXp5_stockWaits(void)
{
    struct FM_StockDisplayXp5Waits *w = &FM_StockDisplayXp5_waits;
    const uint32_t count = FM_StockDisplayXp5_busyWaits;
    const uint32_t now = FM_TimerClock_milliseconds();
    if (count != w->seen) {
        w->seen = count;
        w->seen_ms = now;
        w->holding = 1;
    }
    if (w->holding && now - w->seen_ms < (uint32_t)HOLD_MS) {
        ++w->held;
        return 1;
    }
    w->holding = 0;
    ++w->free;
    return 0;
}
