/* Host substitutes for the services work names: one mutex stands for the
 * critical section, one arena for the memory placement, and the clock and
 * timer are driven by the test. */
#include <assert.h>
#include <pthread.h>
#include <string.h>

#include "fake.h"
#include "fm_critical_sections.h"
#include "fm_memory.h"

static pthread_mutex_t critical = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t timer_lock = PTHREAD_MUTEX_INITIALIZER;

unsigned int fake_now = 1000;
unsigned int fake_timer_starts, fake_timer_stops, fake_last_ms;
unsigned int fake_created;
int fake_start_error, fake_stop_error;
unsigned int fake_armed;

static FM_TimerClockCallback captured;
static unsigned int next_handle;

FM_CriticalToken FM_Critical_localEnter(void)
{
    pthread_mutex_lock(&critical);
    return 0;
}

void FM_Critical_localLeave(FM_CriticalToken token)
{
    (void)token;
    pthread_mutex_unlock(&critical);
}

FM_CriticalToken FM_Critical_lock(FM_CriticalLock *lock)
{
    (void)lock;
    pthread_mutex_lock(&critical);
    return 0;
}

int FM_Critical_tryLock(FM_CriticalLock *lock, FM_CriticalToken *token)
{
    (void)lock;
    *token = 0;
    return pthread_mutex_trylock(&critical) == 0;
}

void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token)
{
    (void)lock;
    (void)token;
    pthread_mutex_unlock(&critical);
}

void FM_Critical_publish(void) { __sync_synchronize(); }
unsigned int FM_Critical_coreCount(void) { return 2; }

static unsigned char arena[4096] __attribute__((aligned(8)));
static unsigned int arena_used;

struct FM_MemoryBlock FM_Memory_reserveSession(unsigned int bytes, unsigned int alignment,
                                               enum FM_MemoryShare share)
{
    struct FM_MemoryBlock block = {0, 0, FM_MEMORY_CACHED};
    unsigned int start = (arena_used + alignment - 1) & ~(alignment - 1);
    (void)share;
    if (!bytes || start + bytes > sizeof arena) return block;
    block.address = arena + start;
    block.bytes = bytes;
    arena_used = start + bytes;
    return block;
}

struct FM_MemoryBlock FM_Memory_reservePlanned(struct fm_memory_place *places, unsigned int count,
                                               unsigned int bytes, unsigned int alignment,
                                               enum FM_MemoryShare share)
{
    (void)places;
    (void)count;
    return FM_Memory_reserveSession(bytes, alignment, share);
}

struct FM_MemoryBlock FM_Memory_reserveLease(unsigned int bytes, unsigned int alignment,
                                             enum FM_MemoryShare share)
{
    return FM_Memory_reserveSession(bytes, alignment, share);
}

void FM_Memory_release(struct FM_MemoryBlock block) { (void)block; }
int FM_Memory_available(struct FM_MemoryAvailability *out) { (void)out; return 0; }

void *FM_Memory_heapAllocate(unsigned int bytes) { (void)bytes; return 0; }
void FM_Memory_heapFree(void *block) { (void)block; }

unsigned int FM_TimerClock_milliseconds(void) { return fake_now; }

int FM_TimerClock_start(FM_TimerClockTimer *timer, unsigned int milliseconds,
                        FM_TimerClockCallback callback)
{
    int status = 0;
    pthread_mutex_lock(&timer_lock);
    ++fake_timer_starts;
    fake_last_ms = milliseconds;
    if (fake_start_error) status = fake_start_error;
    else {
        captured = callback;
        fake_armed = 1;
        ++fake_created;
        timer->handle = ++next_handle;
        timer->running = 1;
    }
    pthread_mutex_unlock(&timer_lock);
    return status;
}

int FM_TimerClock_stop(FM_TimerClockTimer *timer)
{
    int status = 0;
    pthread_mutex_lock(&timer_lock);
    ++fake_timer_stops;
    if (fake_stop_error) status = fake_stop_error;
    else if (timer->running) {
        fake_armed = 0;
        --fake_created;
    }
    timer->running = 0;
    pthread_mutex_unlock(&timer_lock);
    return status;
}

int FM_TimerClock_cancel(unsigned int handle)
{
    int status = 0;
    (void)handle;
    pthread_mutex_lock(&timer_lock);
    ++fake_timer_stops;
    if (fake_stop_error) status = fake_stop_error;
    else {
        fake_armed = 0;
        --fake_created;
    }
    pthread_mutex_unlock(&timer_lock);
    return status;
}

void fake_advance(unsigned int ms)
{
    __atomic_add_fetch(&fake_now, ms, __ATOMIC_RELAXED);
}

FM_TimerClockCallback fake_callback(void)
{
    FM_TimerClockCallback callback;
    pthread_mutex_lock(&timer_lock);
    callback = captured;
    pthread_mutex_unlock(&timer_lock);
    return callback;
}

void fake_fire(void)
{
    FM_TimerClockCallback callback;
    pthread_mutex_lock(&timer_lock);
    assert(captured);
    callback = captured;
    fake_armed = 0;
    pthread_mutex_unlock(&timer_lock);
    callback();
}
