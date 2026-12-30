#include <assert.h>
#include <pthread.h>
#include "target/fm_critical_provider.h"

static _Thread_local unsigned int core = 1, masked;
static FM_CriticalLock lock;
static enum FM_CriticalFaultKind fault_kind;
static unsigned int fault_owner;
static const void *fault_caller;

FM_CriticalToken FM_CriticalProvider_mask(void)
{
    unsigned int previous = masked;
    masked = 1;
    return previous;
}
void FM_CriticalProvider_restore(FM_CriticalToken previous) { masked = previous; }
unsigned int FM_CriticalProvider_coreCount(void) { return 2; }
unsigned int FM_CriticalProvider_core(void) { return core; }
void FM_CriticalProvider_fault(enum FM_CriticalFaultKind kind, volatile unsigned int *word,
                               unsigned int owner, const void *caller)
{
    assert(word == &lock.word);
    fault_kind = kind;
    fault_owner = owner;
    fault_caller = caller;
}

static void *other_core(void *unused)
{
    FM_CriticalToken token;
    (void)unused;
    core = 2;
    token = FM_Critical_lock(&lock);
    assert(lock.word == 2);
    FM_Critical_unlock(&lock, token);
    return 0;
}

int main(void)
{
    pthread_t thread;
    FM_CriticalToken first, nested;

    /* The word names its holder's core. */
    first = FM_Critical_lock(&lock);
    assert(lock.word == 1 && !fault_kind);

    /* The same core spinning again can never be released: reported. */
    nested = FM_Critical_lock(&lock);
    assert(fault_kind == FM_CRITICAL_FAULT_RECURSION && fault_owner == 1 && fault_caller);
    FM_Critical_localLeave(nested);
    fault_kind = 0;

    /* tryLock records its holder too. */
    FM_Critical_unlock(&lock, first);
    assert(lock.word == 0 && !masked);
    assert(FM_Critical_tryLock(&lock, &first) && lock.word == 1);
    FM_Critical_unlock(&lock, first);

    /* Another core holds it: no fault, it waits for the release. */
    assert(pthread_create(&thread, 0, other_core, 0) == 0);
    assert(pthread_join(thread, 0) == 0);
    assert(!fault_kind && lock.word == 0);

    /* A holder on another core that never releases times out. */
    lock.word = 2;
    FM_Critical_spinChecked(&lock.word, (const void *)0x1234);
    assert(fault_kind == FM_CRITICAL_FAULT_TIMEOUT && fault_owner == 2
           && fault_caller == (const void *)0x1234);
    return 0;
}
