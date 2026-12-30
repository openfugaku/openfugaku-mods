#include <stdint.h>

#include "x70mod.h"
#include "fm_critical_sections.h"
#include "platform/osal/dispatch_task_lifecycle.h"
#include "../include/target/fm_tasks_provider.h"

#define TASK_SLOTS 8

struct TaskSlot {
    int id;
    int hold;
    FM_TaskFunction entry;
    void *context;
    volatile unsigned int parked;
    unsigned char used;
};

static X70_SHARED struct TaskSlot task_slots[TASK_SLOTS];
static X70_SHARED volatile unsigned int busy;
static const struct FM_TasksHolder *tasks_holder;

extern volatile unsigned int kernel0_running_task, kernel1_running_task;
extern volatile unsigned int kernel0_interrupt_nesting, kernel1_interrupt_nesting;
extern unsigned char kernel0_task_table[], kernel1_task_table[];
extern int dispatch_destroy_task_object(unsigned int object);
extern int dispatch_startup_create_task(unsigned int type, int start,
                                        const struct dispatch_startup_task_configuration *configuration);
extern int dispatch_delay_ticks(int ticks);
extern int kernel_sleep_task(void);
/* X-Q1 1.21, X-Q2 1.01 and X-T1 5.52 do not locate this call. */
extern int dispatch_signal_task_or_current(unsigned int task) __attribute__((weak));

unsigned int FM_Tasks_providerEnter(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
    FM_Critical_spin(&busy);
    return cpsr;
}

void FM_Tasks_providerLeave(unsigned int cpsr)
{
    FM_Critical_spinRelease(&busy);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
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
    if (!slot->used || slot->id <= 0) return 0;
    if (!slot->parked) return 1;
    dispatch_destroy_task_object((unsigned int)slot->id);
    slot->id = 0;
    return 0;
}

static struct TaskSlot *taskSlot(FM_TaskId task)
{
    unsigned int index = task - 1;
    if (!task || index >= TASK_SLOTS || !task_slots[index].used) return 0;
    return &task_slots[index];
}


/* The running task's place in its core's table, from 1; FM_TASK_INTERRUPT
 * while the core's interrupt nesting count is up; 0 for a running-task word
 * that names no table entry. Reads only, so any core and any handler may ask. */
static unsigned int runningNative(unsigned int cpu)
{
    unsigned int running = cpu ? kernel1_running_task : kernel0_running_task;
    unsigned int nesting = cpu ? kernel1_interrupt_nesting : kernel0_interrupt_nesting;
    unsigned int base = (unsigned int)(unsigned long)(cpu ? kernel1_task_table : kernel0_task_table);
    unsigned int offset = running - base, index;
    if (nesting) return FM_TASK_INTERRUPT;
    if (offset >= 120u * 0x38u) return 0;
    /* offset / 0x38 for an offset inside the table (0x38 is 8 * 7, and 9363
     * is 65536 / 7 rounded up), without the runtime's division routine, which
     * a plain division calls here: this runs for every log record. */
    index = ((offset >> 3) * 9363u) >> 16;
    return index * 0x38u == offset ? index + 1u : 0;
}

unsigned int FM_Tasks_providerNative(unsigned int *processor)
{
    unsigned int cpu = FM_Tasks_providerCore(), native = runningNative(cpu);
    *processor = cpu;
    return native == FM_TASK_INTERRUPT ? 0 : native;
}

struct FM_TasksCapabilities FM_Tasks_providerCapabilities(void)
{
    struct FM_TasksCapabilities capabilities = {0};
    capabilities.start = 1;
    capabilities.park = 1;
    capabilities.wake = 1;
    capabilities.stop = 1;
    capabilities.current = 1;
    capabilities.defer = FM_TasksExr2Priority_present();
    if (!dispatch_signal_task_or_current) capabilities.wake = 0;
    return capabilities;
}

FM_TaskId FM_Tasks_providerStart(const struct FM_TaskConfig *config)
{
    struct dispatch_startup_task_configuration native;
    struct TaskSlot *slot = 0;
    unsigned int token, index = 0, i;
    int hold, id;
    if (!config || !config->entry || !config->stack || config->cores != 1u) return 0;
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
    native = (struct dispatch_startup_task_configuration){
        .entry = (void (*)(void))config->entry,
        .priority = config->priority,
        .stack_size = config->stack_bytes,
        .stack = config->stack,
        .argument = config->context};
    id = dispatch_startup_create_task(0, 1, &native);
    if (id <= 0) {
        FM_Tasks_providerRelease(hold);
        slot->used = 0;
        slot->hold = 0;
        slot->entry = 0;
        slot->context = 0;
        return 0;
    }
    slot->id = id;
    return (FM_TaskId)(index + 1);
}

bool FM_Tasks_providerPark(FM_TaskId task, uint32_t milliseconds)
{
    struct TaskSlot *slot = taskSlot(task);
    if (!slot) return false;
    slot->parked = 1;
    if (milliseconds) dispatch_delay_ticks(milliseconds);
    else kernel_sleep_task();
    slot->parked = 0;
    return true;
}

bool FM_Tasks_providerWake(FM_TaskId task)
{
    struct TaskSlot *slot = taskSlot(task);
    if (!slot || slot->id <= 0 || !dispatch_signal_task_or_current) return false;
    return dispatch_signal_task_or_current((unsigned int)slot->id) == 0;
}

bool FM_Tasks_providerStop(FM_TaskId task)
{
    struct TaskSlot *slot = taskSlot(task);
    int hold;
    if (!slot) return false;
    if (stopTask(slot) != 0) return false;
    hold = slot->hold;
    slot->hold = 0;
    slot->used = 0;
    slot->entry = 0;
    slot->context = 0;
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

bool FM_Tasks_providerCurrent(struct FM_TaskRunning *out)
{
    unsigned int native, i;
    if (!out) return false;
    out->core = FM_Tasks_providerCore();
    native = runningNative(out->core);
    out->native = native;
    out->task = 0;
    for (i = 0; i < TASK_SLOTS; ++i)
        if (task_slots[i].used && task_slots[i].id > 0 &&
            (unsigned int)task_slots[i].id == native) {
            out->task = i + 1u;
            break;
        }
    return true;
}
