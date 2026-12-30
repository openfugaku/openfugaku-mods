#include <stdint.h>

#include "x70mod.h"
#include "xpp_stock_entry.h"
#include "../include/target/fm_tasks_provider.h"

#define TASK_SLOTS 8
#define FM_TASK_CLOSING (1u << 31)

struct NativeTaskConfig {
    void (*entry)(void *);
    unsigned int priority, stack_bytes;
    void *stack, *argument;
    const char *name;
};

struct TaskSlot {
    int id;
    int hold;
    FM_TaskFunction entry;
    void *context;
    volatile unsigned int parked;
    unsigned int notifications;
    unsigned char used;
};

static X70_SHARED struct TaskSlot task_slots[TASK_SLOTS];
static X70_SHARED volatile unsigned int busy;
static const struct FM_TasksHolder *tasks_holder;

extern int dispatch_auto_task_create(unsigned int, int, const struct NativeTaskConfig *);
extern int dispatch_auto_task_destroy(unsigned int);
extern int dispatch_auto_task_activate(unsigned int);
extern int dispatch_auto_task_wait(int);
extern int dispatch_auto_task_notify(unsigned int);
extern int dispatch_delay_request(int);
extern unsigned int dispatch_current_task(void);
#if defined(FM_TASKS_HOST_TEST)
extern bool FM_TasksHostTest_interrupt;
#endif
#ifdef __arm__
__attribute__((long_call))
#endif
extern int dispatch_task_allowed_cores(unsigned int, unsigned int);

/* Cores a task may name. Bit n is core n; the kernel setter rejects an empty
 * low-4-bit mask and drops bits above 3. The X-Processor Pro bodies run two
 * cores; X-Processor 4 runs four. */
#ifndef FM_TASK_CORE_MASK
#if defined(XP4_TARGET)
#define FM_TASK_CORE_MASK 0xfu
#else
#define FM_TASK_CORE_MASK 3u
#endif
#endif

unsigned int FM_Tasks_providerEnter(void)
{
#if defined(FM_TASKS_HOST_TEST)
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return 0;
#else
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return cpsr;
#endif
}

void FM_Tasks_providerLeave(unsigned int cpsr)
{
#if defined(FM_TASKS_HOST_TEST)
    (void)cpsr;
    __sync_lock_release(&busy);
#else
    __sync_lock_release(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
#endif
}

void FM_Tasks_providerSetHolder(const struct FM_TasksHolder *holder)
{
    unsigned int token = FM_Tasks_providerEnter();
    tasks_holder = holder;
    FM_Tasks_providerLeave(token);
}

int FM_Tasks_providerAcquire(int (*stop)(void *context), void *context)
{
    const struct FM_TasksHolder *current;
    unsigned int token = FM_Tasks_providerEnter();
    current = tasks_holder;
    FM_Tasks_providerLeave(token);
    return current && current->hold ? current->hold(stop, context) : 0;
}

void FM_Tasks_providerRelease(int handle)
{
    const struct FM_TasksHolder *current;
    unsigned int token;
    if (handle <= 0) return;
    token = FM_Tasks_providerEnter();
    current = tasks_holder;
    FM_Tasks_providerLeave(token);
    if (current && current->release) current->release(handle);
}

static int stopTask(void *context)
{
    struct TaskSlot *slot = context;
    int status;
    unsigned int previous = __atomic_fetch_or(&slot->notifications, FM_TASK_CLOSING,
                                               __ATOMIC_ACQ_REL);
    if (previous & ~FM_TASK_CLOSING) return 1;
    if (slot->id > 0) {
        if (!slot->parked) return 1;
        status = dispatch_auto_task_destroy((unsigned int)slot->id);
        if (status) return 1;
        slot->id = 0;
    }
    return 0;
}

static struct TaskSlot *taskSlot(FM_TaskId task)
{
    unsigned int index = task - 1;
    if (!task || index >= TASK_SLOTS || !task_slots[index].used) return 0;
    return &task_slots[index];
}

struct FM_TasksCapabilities FM_Tasks_providerCapabilities(void)
{
    struct FM_TasksCapabilities capabilities = {0};
    capabilities.start = 1;
    capabilities.park = 1;
    capabilities.wake = 1;
    capabilities.stop = 1;
    capabilities.current = 1;
    return capabilities;
}

static void clearSlot(struct TaskSlot *slot)
{
    slot->used = 0;
    slot->id = 0;
    slot->hold = 0;
    slot->entry = 0;
    slot->context = 0;
    slot->parked = 0;
    slot->notifications = 0;
}

FM_TaskId FM_Tasks_providerStart(const struct FM_TaskConfig *config)
{
    struct NativeTaskConfig native;
    struct TaskSlot *slot = 0;
    unsigned int token, index = 0, i;
    int hold, id, status;
    if (!config || !config->entry || !config->stack ||
        !config->priority || config->priority > 254u ||
        !config->cores || (config->cores & ~FM_TASK_CORE_MASK)) return 0;
#ifdef XPP_THUMB_MODS
    /* Stock creates the task in ARM state: hand it the entry's ARM veneer,
     * as lib/lifetime/task did, and refuse when the build emitted none. */
    FM_TaskFunction entry = XPP_STOCK_ENTRY(config->entry);
    if (!entry) return 0;
#else
    FM_TaskFunction entry = config->entry;
#endif
    token = FM_Tasks_providerEnter();
    for (i = 0; i < TASK_SLOTS; ++i)
        if (!task_slots[i].used) {
            slot = &task_slots[i];
            index = i;
            slot->used = 1;
            slot->entry = config->entry;
            slot->context = config->context;
            slot->parked = 0;
            slot->id = 0;
            slot->hold = 0;
            slot->notifications = FM_TASK_CLOSING;
            break;
        }
    FM_Tasks_providerLeave(token);
    if (!slot) return 0;
    hold = FM_Tasks_providerAcquire(stopTask, slot);
    if (hold <= 0) {
        slot->used = 0;
        return 0;
    }
    slot->hold = hold;
    native = (struct NativeTaskConfig){entry, config->priority, config->stack_bytes,
                                       config->stack, config->context, config->name};
    id = dispatch_auto_task_create(0, 0, &native);
    if (id <= 0) {
        FM_Tasks_providerRelease(hold);
        clearSlot(slot);
        return 0;
    }
    slot->id = id;
    slot->parked = 1;                 /* native task is still dormant */
    status = dispatch_task_allowed_cores((unsigned int)id, config->cores);
    if (!status) status = dispatch_auto_task_activate((unsigned int)id);
    if (status) {
        (void)stopTask(slot);
        FM_Tasks_providerRelease(hold);
        clearSlot(slot);
        return 0;
    }
    __atomic_store_n(&slot->notifications, 0u, __ATOMIC_RELEASE);
    return (FM_TaskId)(index + 1);
}

bool FM_Tasks_providerPark(FM_TaskId task, uint32_t milliseconds)
{
    struct TaskSlot *slot = taskSlot(task);
    int status;
    if (!slot) return false;
    slot->parked = 1;
    status = milliseconds ? dispatch_delay_request((int)milliseconds) : dispatch_auto_task_wait(-1);
    /* A failed wait ends the native entry: keep the slot parked so TEARDOWN
     * deletes a dormant task rather than one that is still running. */
    if (status) return false;
    slot->parked = 0;
    return true;
}

#ifdef XP4_TARGET
int FM_Tasks_waitWake(uint32_t milliseconds)
{
    /* A timed sleep consumes a wake already posted from an IRQ; a delay
     * request does not. Keep the active job non-parked while DMA owns it. */
    if (milliseconds > INT32_MAX) return -17;
    return dispatch_auto_task_wait((int)milliseconds);
}
#endif

bool FM_Tasks_providerWake(FM_TaskId task)
{
    struct TaskSlot *slot = taskSlot(task);
    unsigned int notifications;
    int id, status;
    if (!slot || slot->id <= 0) return false;
    notifications = __atomic_load_n(&slot->notifications, __ATOMIC_RELAXED);
    do {
        if (notifications & FM_TASK_CLOSING) return false;
    } while (!__atomic_compare_exchange_n(&slot->notifications, &notifications,
                                          notifications + 1, 0,
                                          __ATOMIC_ACQUIRE, __ATOMIC_RELAXED));
    id = slot->id;
    status = id > 0 ? dispatch_auto_task_notify((unsigned int)id) : -16;
    __atomic_fetch_sub(&slot->notifications, 1u, __ATOMIC_RELEASE);
    return status == 0;
}

bool FM_Tasks_providerStop(FM_TaskId task)
{
    struct TaskSlot *slot = taskSlot(task);
    int hold;
    if (!slot) return false;
    if (stopTask(slot) != 0) return false;
    hold = slot->hold;
    clearSlot(slot);
    FM_Tasks_providerRelease(hold);
    return true;
}

bool FM_Tasks_providerOnUi(FM_TaskFunction function, void *context)
{
    (void)function;
    (void)context;
    return false;
}

FM_TimerId FM_Tasks_providerAfter(uint32_t milliseconds,
                                  FM_TasksTimerCallback callback, void *context,
                                  bool repeat)
{
    (void)milliseconds;
    (void)callback;
    (void)context;
    (void)repeat;
    return 0;
}

bool FM_Tasks_providerCancel(FM_TimerId timer)
{
    (void)timer;
    return false;
}

bool FM_Tasks_providerOnStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                              void *context)
{
    (void)stack;
    (void)function;
    (void)context;
    return false;
}

/* Stock's interrupt body runs in IRQ mode on the IRQ stack (X-T20 2.11:
 * xt20_irq_acknowledge_call, after the kernel's context save), so the mode
 * bits tell a handler from a task. FIQ is counted with it. */
static bool inInterrupt(void)
{
#if defined(FM_TASKS_HOST_TEST)
    return FM_TasksHostTest_interrupt;
#else
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    cpsr &= 0x1fu;
    return cpsr == 0x12u || cpsr == 0x11u;
#endif
}

bool FM_Tasks_providerCurrent(struct FM_TaskRunning *out)
{
    unsigned int native, i;
    if (!out) return false;
    native = dispatch_current_task();
    out->core = 0;
    out->task = 0;
    out->native = inInterrupt() ? FM_TASK_INTERRUPT : native;
    for (i = 0; i < TASK_SLOTS; ++i)
        if (task_slots[i].used && task_slots[i].id > 0 &&
            (unsigned int)task_slots[i].id == native) {
            out->task = i + 1u;
            break;
        }
    return true;
}

bool FM_Tasks_providerDefer(struct FM_TaskStanding *standing)
{
    (void)standing;
    return false;
}

void FM_Tasks_providerEndDefer(const struct FM_TaskStanding *standing)
{
    (void)standing;
}
