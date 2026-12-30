#include "../include/x70_timer_clock.h"
#include "x70mod.h"
#include "tick_milliseconds.h"
#include "gen/timer_clock_exr2_target.generated.h"

X70_SHARED struct timer_clock_state x70_timer_clock_state;

unsigned int FM_TimerClock_rawMilliseconds(void)
{
    return *(volatile unsigned int *)TIMER_CLOCK_EXR2_KERNEL_TICK_WORD_ADDRESS;
}

int FM_TimerClock_raw(struct timer_clock_raw *raw)
{
    unsigned int first, attempt;
    /* CPU0's kernel tick (kernel_timer_tick, kernel0 0x44e68) is the epoch
     * on either executing core.
     * Timer0 count/reload/control are 0xfff91000/4/8. Do not infer count
     * direction from dispatch_get_timer_snapshot's subtraction convention. */
    for (attempt = 0; attempt < 8; ++attempt) {
        first = FM_TimerClock_rawMilliseconds();
        raw->reload = *(volatile unsigned int *)0xfff91004u;
        raw->control = *(volatile unsigned int *)0xfff91008u;
        raw->count = *(volatile unsigned int *)0xfff91000u;
        raw->tick = FM_TimerClock_rawMilliseconds();
        if (first == raw->tick)
            return raw->control == 0x23u && raw->reload == 30000u && raw->tick % 10u == 0u
                ? 0 : -1;
    }
    return -4;
}
FM_CORE1_CODE(FM_TimerClock_raw);  /* timer_clock_read's reader, on core 1 too (FM_Log) */

int x70_timer_clock_read(struct timer_clock_sample *out)
{
    return timer_clock_read(&x70_timer_clock_state, FM_TimerClock_raw, X70_TIMER_CLOCK_COUNTS_PER_TICK, out);
}
FM_CORE1_DISPATCH(timer_clock_read);  /* its reader: FM_TimerClock_raw, this body's only one */

extern int ui_sys_start_timer(int id, int milliseconds, void (*callback)(void), int *handle);
extern int ui_sys_stop_timer(int handle);

/* Every other id repeats until it is stopped. */
#define TIMER_CLOCK_ONESHOT TIMER_CLOCK_EXR2_UI_TIMER_ONESHOT_ID

/* Bodies whose stock expiry loop calls a one-shot's callback before it
 * releases the slot name the stock timer table (target field
 * ui_timer_late_release_table); the others name 0. On those bodies the loop
 * releases the slot by index after the callback returns, without checking its
 * handle: stopping the firing timer from its own callback frees the slot, the
 * next start takes it, and the loop then releases the new timer. A one-shot
 * whose remaining tick count is already 0 is that loop's: it runs its callback
 * and releases the slot itself, so stop leaves it alone. Table: 32 handle
 * words, then from +0x84 one 0x14-byte row per slot (state 1 = armed,
 * remaining ticks, reload, periodic, callback). */
#define TIMER_CLOCK_LATE_RELEASE_TABLE TIMER_CLOCK_EXR2_UI_TIMER_LATE_RELEASE_TABLE
#define TIMER_CLOCK_SLOTS 32u

/* Bodies that release first compile none of this: their stop and cancel are
 * the stock calls alone. */
#if TIMER_CLOCK_LATE_RELEASE_TABLE
static int released_by_stock(unsigned int handle)
{
    const volatile unsigned int *table = (const volatile unsigned int *)TIMER_CLOCK_LATE_RELEASE_TABLE;
    unsigned int slot;
    if (!handle) return 0;
    for (slot = 0; slot < TIMER_CLOCK_SLOTS; ++slot) {
        const volatile unsigned int *row = table + 0x21u + slot * 5u;
        if (table[slot] != handle) continue;
        return row[0] == 1u && row[1] == 0u && row[3] == 0u;
    }
    return 0;
}
#endif

#define TICK_ATTEMPTS 4u

static struct tick_sample tick_sample(void)
{
    struct tick_sample at;
    unsigned int attempt;
    for (attempt = 0; attempt < TICK_ATTEMPTS; ++attempt) {
        at.tick = FM_TimerClock_rawMilliseconds();
        at.count = *(volatile unsigned int *)0xfff91000u;
        if (at.tick == FM_TimerClock_rawMilliseconds()) return at;
    }
    /* Preempted across a tick every time: the tick alone is never ahead. */
    at.tick = FM_TimerClock_rawMilliseconds();
    at.count = 0;
    return at;
}

/* One attempt. GCC's __sync_bool_compare_and_swap repeats a refused STREX
 * without a limit. */
static int replace_once(volatile unsigned int *word, unsigned int seen, unsigned int now)
{
    unsigned int found, refused = 1;
    __asm__ volatile(
        "ldrex %0, [%2]\n\t"
        "cmp %0, %3\n\t"
        "bne 1f\n\t"
        "strex %1, %4, [%2]\n"
        "1:"
        : "=&r"(found), "+&r"(refused) : "r"(word), "r"(seen), "r"(now) : "cc", "memory");
    return !refused;
}

/* Not stock's dispatch_get_milliseconds: it subtracts the count from the
 * reload, but timer0 counts up on the camera, so within each 10 ms that clock
 * runs backwards and an unsigned elapsed time can come out near 2^32.
 * CPU0 only, tasks and interrupts alike: `latest` is ordinary cached storage,
 * which the build refuses to code core 1 runs. */
unsigned int FM_TimerClock_milliseconds(void)
{
    static unsigned int latest;
    return tick_milliseconds(&latest, tick_sample, replace_once);
}

int FM_TimerClock_start(FM_TimerClockTimer *timer, unsigned int milliseconds,
                        FM_TimerClockCallback callback)
{
    int status;
    if (!timer || !callback || milliseconds > 0x7fffffffu) return -22;
    status = ui_sys_start_timer((int)TIMER_CLOCK_ONESHOT, (int)milliseconds,
                                callback, (int *)&timer->handle);
    timer->running = status == 0;
    return status;
}

int FM_TimerClock_stop(FM_TimerClockTimer *timer)
{
    if (!timer || !timer->running) return 0;
    timer->running = 0;
#if TIMER_CLOCK_LATE_RELEASE_TABLE
    if (released_by_stock(timer->handle)) return 0;
#endif
    return ui_sys_stop_timer((int)timer->handle);
}

int FM_TimerClock_cancel(unsigned int handle)
{
#if TIMER_CLOCK_LATE_RELEASE_TABLE
    if (released_by_stock(handle)) return 0;
#endif
    return ui_sys_stop_timer((int)handle);
}
