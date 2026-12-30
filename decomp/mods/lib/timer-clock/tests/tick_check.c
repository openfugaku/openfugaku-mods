/* The EXR II millisecond clock over a modeled timer0: 30,000 counts a period,
 * counting up as the camera does, and a tick word its interrupt advances. */
#include "../exr2/tick_milliseconds.h"
#include <assert.h>

#define PERIOD 30000ull

static unsigned long long counts;   /* 3 MHz counts since the start */
static unsigned int masked;         /* periods whose tick interrupt has not run */
static unsigned int latest;
static void (*preempt)(void);       /* runs once, inside the next sample */

static struct tick_sample sample(void)
{
    struct tick_sample at = {(unsigned int)((counts / PERIOD - masked) * 10u), (unsigned int)(counts % PERIOD)};
    if (preempt) { void (*now)(void) = preempt; preempt = 0; now(); }
    return at;
}

static int refuse;                  /* the store never succeeds */
static void (*interrupt)(void);     /* runs once, between the sample and the store */
static int replace(volatile unsigned int *word, unsigned int seen, unsigned int now)
{
    if (interrupt) { void (*run)(void) = interrupt; interrupt = 0; run(); }
    if (refuse || *word != seen) return 0;
    *word = now;
    return 1;
}

static unsigned int clock_ms(void) { return tick_milliseconds(&latest, sample, replace); }

/* What stock's dispatch_get_milliseconds computes from the same registers. */
static unsigned int stock_ms(void)
{
    const struct tick_sample at = sample();
    return at.tick + (unsigned int)((PERIOD - at.count) * 10u / PERIOD);
}

static void another_task(void)
{
    counts += 50 * 3000;
    assert(clock_ms() == counts / 3000);
}

int main(void)
{
    unsigned int previous = 0, stock_previous = 0, stock_went_back = 0;
    /* Every millisecond of three periods, and each side of every reload. */
    for (counts = 0; counts < 3 * PERIOD; counts += 7) {
        const unsigned int now = clock_ms(), stock = stock_ms();
        assert(now == counts / 3000);
        assert(now >= previous && now - previous <= 1);
        stock_went_back += stock < stock_previous;
        previous = now;
        stock_previous = stock;
    }
    assert(stock_went_back > 20);   /* the fault this clock exists to avoid */

    /* The reload before its interrupt: the clock stands, then catches up. */
    counts = 10 * PERIOD - 1;
    assert(clock_ms() == 99);
    masked = 1;
    for (counts = 10 * PERIOD; counts < 11 * PERIOD; counts += 1000) assert(clock_ms() == 99);
    masked = 0;
    counts = 11 * PERIOD;
    assert(clock_ms() == 110);

    /* A task preempted inside its sample does not take the clock back. */
    counts += 3000;
    preempt = another_task;
    assert(clock_ms() == 161);
    assert(latest == 161);

    /* Nor does one interrupted between its sample and its store. */
    counts += 3000;
    interrupt = another_task;
    assert(clock_ms() == 212);
    assert(latest == 212);

    /* A store that never succeeds: every call returns, and time goes on. */
    refuse = 1;
    previous = clock_ms();
    for (masked = 0; counts < 40 * PERIOD; counts += 1000) {
        const unsigned int now = clock_ms();
        assert(now == counts / 3000 && now >= previous);
        previous = now;
    }
    refuse = 0;

    counts = 0;                     /* a restarted tick word is followed */
    assert(clock_ms() == 0);

    /* Across the 32-bit wrap of the tick word. */
    latest = 0;
    counts = (0x100000000ull / 10u + 1u) * PERIOD - 3000u;
    previous = clock_ms();
    counts += 3000u;
    assert(clock_ms() - previous == 1);
    return 0;
}
