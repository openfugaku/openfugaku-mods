#include <assert.h>
#include <pthread.h>
#include "target/fm_critical_provider.h"

static _Thread_local unsigned int masked;
static FM_CriticalLock lock;
static unsigned int count;

FM_CriticalToken FM_CriticalProvider_mask(void)
{
    unsigned int previous = masked;
    masked = 1;
    return previous;
}
void FM_CriticalProvider_restore(FM_CriticalToken previous) { masked = previous; }
unsigned int FM_CriticalProvider_coreCount(void) { return 2; }

static void *try_locked(void *unused)
{
    FM_CriticalToken token = 42;
    (void)unused;
    assert(!FM_Critical_tryLock(&lock, &token));
    assert(token == 42 && !masked);
    return 0;
}

static void *increment(void *unused)
{
    unsigned int i;
    (void)unused;
    for (i = 0; i < 10000; ++i) {
        FM_CriticalToken token = FM_Critical_lock(&lock);
        assert(masked);
        ++count;
        FM_Critical_unlock(&lock, token);
        assert(!masked);
    }
    return 0;
}

int main(void)
{
    pthread_t threads[4];
    FM_CriticalToken first, nested;
    unsigned int i;
    assert(FM_Critical_coreCount() == 2);
    first = FM_Critical_localEnter();
    nested = FM_Critical_localEnter();
    assert(masked && first == 0 && nested == 1);
    FM_Critical_localLeave(nested);
    assert(masked);
    FM_Critical_localLeave(first);
    assert(!masked);
    first = FM_Critical_lock(&lock);
    assert(pthread_create(&threads[0], 0, try_locked, 0) == 0);
    assert(pthread_join(threads[0], 0) == 0);
    FM_Critical_unlock(&lock, first);
    assert(FM_Critical_tryLock(&lock, &first));
    FM_Critical_unlock(&lock, first);
    for (i = 0; i < 4; ++i) assert(pthread_create(&threads[i], 0, increment, 0) == 0);
    for (i = 0; i < 4; ++i) assert(pthread_join(threads[i], 0) == 0);
    FM_Critical_publish();
    assert(count == 40000 && !masked);
    return 0;
}
