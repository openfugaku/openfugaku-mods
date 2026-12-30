/* The one-shot timers and millisecond clock of the X-Processor 5 bodies whose
 * ledger locates ThreadX's timer calls: X-H2S 7.30 and X-E5 1.12. A ThreadX
 * expiry runs in the timer thread, which must not block, so it only posts the
 * run to the UI system thread; the generation check drops an expiry still
 * queued for a stopped or restarted timer. */
#include "../../include/x70_timer_clock.h"
#include "api.h"

typedef unsigned int u32;
typedef unsigned long uptr;

#define TICK_MS 10u
#define TX_TIMER_BYTES 0x60u
#define TIMER_CLOCK_SLOTS 16u

struct timer_slot {
    unsigned long long control[TX_TIMER_BYTES / 8];
    void (*volatile callback)(void);
    volatile u32 generation;
    u32 claimed;
};

static struct timer_slot slots[TIMER_CLOCK_SLOTS];

static void timer_run(u32 argument)
{
    u32 index = argument & 0xffu;
    void (*callback)(void);
    if (index >= TIMER_CLOCK_SLOTS || slots[index].generation != argument >> 8) return;
    callback = slots[index].callback;
    if (callback) callback();
}

static void timer_expire(u32 index)
{
    if (index < TIMER_CLOCK_SLOTS)
        (void)uisys_post((u32)(uptr)timer_run, index |
                         (slots[index].generation & 0xffffffu) << 8);
}

static int claim_slot(void)
{
    u32 i;
    for (i = 0; i < TIMER_CLOCK_SLOTS; ++i) {
        u32 free_slot = 0;
        if (__atomic_compare_exchange_n(&slots[i].claimed, &free_slot, 1u, 0,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return (int)i;
    }
    return -1;
}

static void release_slot(u32 index)
{
    slots[index].callback = 0;
    slots[index].generation = (slots[index].generation + 1) & 0xffffffu;
    __atomic_store_n(&slots[index].claimed, 0u, __ATOMIC_RELEASE);
}

unsigned int FM_TimerClock_milliseconds(void)
{
    return (unsigned int)tx_time_get() * TICK_MS;
}

int FM_TimerClock_start(FM_TimerClockTimer *timer, unsigned int milliseconds,
                        FM_TimerClockCallback callback)
{
    u32 ticks, status;
    int index;
    if (!timer || !callback || milliseconds > 0x7fffffffu) return -22;
    if ((uptr)timer_run >> 32) return -22;
    index = claim_slot();
    if (index < 0) return -16;
    slots[index].callback = callback;
    ticks = (milliseconds + TICK_MS - 1u) / TICK_MS;
    if (!ticks) ticks = 1;
    status = tx_timer_create(slots[index].control, "fujimod", timer_expire,
                             (u32)index, ticks, 0u, 1u);
    if (status) {
        release_slot((u32)index);
        return -(int)status;
    }
    timer->handle = (unsigned int)index + 1u;
    timer->running = 1;
    return 0;
}

int FM_TimerClock_stop(FM_TimerClockTimer *timer)
{
    u32 index, status;
    if (!timer || !timer->running) return 0;
    timer->running = 0;
    index = timer->handle - 1u;
    if (index >= TIMER_CLOCK_SLOTS) return -22;
    status = tx_timer_deactivate(slots[index].control);
    status |= tx_timer_delete(slots[index].control);
    release_slot(index);
    return status ? -(int)status : 0;
}

int FM_TimerClock_cancel(unsigned int handle)
{
    u32 index, status;
    if (!handle) return 0;
    index = handle - 1u;
    if (index >= TIMER_CLOCK_SLOTS) return -22;
    status = tx_timer_deactivate(slots[index].control);
    status |= tx_timer_delete(slots[index].control);
    release_slot(index);
    return status ? -(int)status : 0;
}
