/* Host substitutes for the services the recorder writes through. Production
 * recorder code is unchanged. */
#include "fm_log.h"
#include "fm_memory.h"
#include "fm_tasks.h"
#include "fm_critical_sections.h"
#include "x70_timer_clock.h"

/* core << 8 | the kernel's task number, 255 for an interrupt handler */
_Thread_local unsigned int log_test_context;
/* When set, the kernel's task number in full. */
_Thread_local unsigned int log_test_native;
_Thread_local unsigned int log_test_tick;
_Thread_local unsigned int log_test_attempts, log_test_refuse;
unsigned int log_test_core_count = FM_LOG_CORES;

static unsigned char log_test_memory[65536];

struct FM_MemoryBlock FM_Memory_reserveSession(unsigned int bytes, unsigned int alignment,
                                               enum FM_MemoryShare share)
{
    struct FM_MemoryBlock block = {0, 0, FM_MEMORY_UNCACHED};
    (void)alignment; (void)share;
    if (bytes > sizeof log_test_memory) return block;
    block.address = log_test_memory; block.bytes = bytes;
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

bool FM_Tasks_current(FM_TaskRunning *out)
{
    if (!out) return false;
    out->core = (log_test_context >> 8) & 255u;
    /* A mod task id, which the recorder must not take for the number. */
    out->task = 3;
    out->native = log_test_native ? log_test_native :
        (log_test_context & 255u) == 255u ? FM_TASK_INTERRUPT : log_test_context & 255u;
    return true;
}

int x70_timer_clock_read(struct timer_clock_sample *out)
{
    out->raw.tick = log_test_tick;
    out->raw.count = 30000u - 123u;
    out->raw.reload = 30000u;
    out->raw.control = 0;
    out->timestamp = log_test_tick * 3000u;
    out->direction = 1;
    return 0;
}

unsigned int FM_Critical_coreCount(void) { return log_test_core_count; }

int FM_Critical_tryLock(FM_CriticalLock *lock, FM_CriticalToken *token)
{
    unsigned int expected = 0;
    *token = 0;
    if (log_test_refuse && ++log_test_attempts == log_test_refuse) return 0;
    return __atomic_compare_exchange_n(&lock->word, &expected, 1, 1,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

void FM_Critical_unlock(FM_CriticalLock *lock, FM_CriticalToken token)
{
    (void)token;
    __atomic_store_n(&lock->word, 0, __ATOMIC_RELEASE);
}

void FM_Critical_publish(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
