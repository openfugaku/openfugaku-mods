/* fm_timer_guard.h on lib/lifetime's `timer` task callbacks. Everything here but
 * start and stop runs on that task. */
#include "fm_timer_guard.h"
#include "x70_lifetime.h"

#define EINVAL_REFUSED (-22)
#define BUSY_REFUSED (-16)

struct FM_TimerGuardReport FM_TimerGuard_report;
static struct FM_TimerGuard *armed;
static struct x70_timer timer;
static unsigned int seen, stale;

/* Clean the word to memory and drop it from every core's instruction cache. */
static void publish(uint64_t site)
{
#ifdef FM_LIFETIME_HOST_TEST
    (void)site;   /* tests/timer_check.c: host data words, no instruction cache to drop */
#else
    __asm__ volatile("dc civac, %0\n\tdsb sy\n\tic ialluis\n\tdsb sy\n\tisb" :: "r"(site)
                     : "memory");
#endif
}

static void restore(struct FM_TimerGuard *guard)
{
    const struct FM_TimerGuardWord *word = guard->words;
    unsigned int count = word ? guard->wordCount : 0;
    for (; count; --count, ++word) {
        volatile unsigned int *site = (volatile unsigned int *)word->address;
        if (*site != word->hooked || word->hooked == word->stock) continue;
        *site = word->stock;
        publish(word->address);
        guard->restored++;
        FM_TimerGuard_report.restored++;
    }
}

static void sample(void)
{
    struct FM_TimerGuard *guard = __atomic_load_n(&armed, __ATOMIC_ACQUIRE);
    unsigned int beat;
    if (!guard) return;
    beat = *guard->heartbeat;
    if (!beat || beat != seen) {
        seen = beat;
        stale = 0;
        return;
    }
    if (++stale < guard->stalePeriods) return;
    if (!guard->tripped) {
        __atomic_add_fetch(&FM_TimerGuard_report.trips, 1, __ATOMIC_RELEASE);
        restore(guard);   /* before the release: what runs next finds stock words */
        if (guard->release) __atomic_store_n(guard->release, 1u, __ATOMIC_RELEASE);
        guard->tripped = 1;
    }
    if (guard->stuck) guard->stuck(guard, stale - guard->stalePeriods);
}

int FM_TimerGuard_start(struct FM_TimerGuard *guard)
{
    struct FM_TimerGuard *none = 0;
    int status;
    if (!guard->heartbeat || !guard->periodMs || !guard->stalePeriods) return EINVAL_REFUSED;
    if (!__atomic_compare_exchange_n(&armed, &none, guard, 0, __ATOMIC_ACQ_REL,
                                     __ATOMIC_ACQUIRE) && none != guard)
        return BUSY_REFUSED;
    guard->tripped = guard->restored = 0;
    seen = stale = 0;
    status = FM_LifetimeTimer_startOnTimerTask(&timer, X70_TIMER_PERIODIC, guard->periodMs, sample);
    if (status) __atomic_store_n(&armed, (struct FM_TimerGuard *)0, __ATOMIC_RELEASE);
    return status;
}

int FM_TimerGuard_stop(struct FM_TimerGuard *guard)
{
    if (__atomic_load_n(&armed, __ATOMIC_ACQUIRE) == guard) (void)x70_timer_stop(&timer);
    if (!FM_LifetimeTimer_quiescent()) return FM_TimerGuard_BUSY;
    (void)__atomic_compare_exchange_n(&armed, &guard, (struct FM_TimerGuard *)0, 0,
                                      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    return 0;
}
