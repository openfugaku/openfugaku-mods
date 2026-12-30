#ifndef FM_TASKS_H
#define FM_TASKS_H

#include <stdbool.h>
#include <stdint.h>

typedef uint32_t FM_TaskId;
typedef uint32_t FM_TimerId;
typedef void (*FM_TaskFunction)(void *context);

/* What a provider can do. Each operation answers separately: a body without
 * own tasks still posts to its UI task, and a body without the larger stack
 * still starts tasks. */
typedef struct FM_TasksCapabilities {
    unsigned char start;
    unsigned char park;
    unsigned char wake;
    unsigned char stop;
    unsigned char onUi;
    unsigned char timers;
    unsigned char stack;
    unsigned char current;
    unsigned char defer;
} FM_TasksCapabilities;

/* channel 0 asks the provider for an automatic id. stack is the caller-owned
 * stack the task runs on; stack_bytes is its size. cores is the mask of
 * processor cores the task may run on. */
typedef struct FM_TaskConfig {
    uint32_t channel;
    uint32_t priority;
    uint32_t stack_bytes;
    FM_TaskFunction entry;
    void *context;
    void *stack;
    const char *name;
    uint32_t cores;
} FM_TaskConfig;

typedef struct FM_TaskStack {
    void *base;
    uint32_t bytes;
} FM_TaskStack;

/* native in an interrupt handler, which runs as no task. */
#define FM_TASK_INTERRUPT 0xffffffffu

/* task is the FM_TaskId of a task FM_Tasks_start made, or the provider's own
 * id where it starts none (X-Processor 5). native is the kernel's number of
 * the running task, a stock task included, counted from 1; 0 where the
 * provider cannot name it, FM_TASK_INTERRUPT in an interrupt handler. */
typedef struct FM_TaskRunning {
    uint32_t core;
    uint32_t task;
    uint32_t native;
} FM_TaskRunning;

/* The calling task's priority before FM_Tasks_defer, which FM_Tasks_endDefer
 * restores. */
typedef struct FM_TaskStanding {
    uint32_t priority;
} FM_TaskStanding;

bool FM_Tasks_capabilities(struct FM_TasksCapabilities *out);
bool FM_Tasks_start(const struct FM_TaskConfig *config, FM_TaskId *task);
/* The running task waits for a wake (0) or a time. The new task may run before
 * FM_Tasks_start stores its id: a zero task means the running one. */
bool FM_Tasks_park(FM_TaskId task, uint32_t milliseconds);
bool FM_Tasks_wake(FM_TaskId task);
#ifdef XP4_TARGET
/* Wait for a queued or new wake without declaring the task idle for
 * teardown. Zero polls. Both wake and expiry return 0: check the caller's
 * completion condition. A negative result is a dispatch error. */
int FM_Tasks_waitWake(uint32_t milliseconds);
#endif
bool FM_Tasks_stop(FM_TaskId task);
bool FM_Tasks_onUi(FM_TaskFunction function, void *context);
FM_TimerId FM_Tasks_after(uint32_t milliseconds, FM_TaskFunction function,
                          void *context, bool repeat);
bool FM_Tasks_cancel(FM_TimerId timer);
bool FM_Tasks_onStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                      void *context);
bool FM_Tasks_current(struct FM_TaskRunning *out);

/* Which processor core runs the caller: 0 on CPU0, which runs stock's UI and
 * the mods' tasks, and 1 and up on the others. Each generation's provider
 * reads the register that tells its cores apart: on EXR II the offset of the
 * core's own debug registers (DBGDSAR), 0x4003 on CPU0 and 0x5003 on core 1
 * (measured on a camera); MPIDR's affinity level 0 on the Cortex-A generations. */
uint32_t FM_Tasks_core(void);

/* The first act of an FM_CPU0_ONLY function (fm_mod_declarations.h): return,
 * with `refused`, on any core but CPU0. The build refuses a declared function
 * that calls anything before FM_Tasks_core, and an EXR II FM_Tasks_core that
 * does not read DBGDSAR (decomp/tools/mod_core1_code.py). */
#define FM_CPU0_ONLY_GUARD(refused) do { if (FM_Tasks_core()) return refused; } while (0)

/* Run the calling task one priority below its own until FM_Tasks_endDefer.
 * Tasks of one priority do not preempt each other, so a long computation in a
 * borrowed stock task keeps every task of its priority waiting until it ends.
 * One of those tasks may drain a message queue whose posts then run out of
 * buffers (EXR II: the record dispatcher shares the capture workers'
 * priority, and a full message pool halts the camera). Deferred, those tasks
 * run as soon as they are ready. False, with nothing changed, when the
 * provider cannot change the task's priority or it is already the lowest. */
bool FM_Tasks_defer(struct FM_TaskStanding *standing);
void FM_Tasks_endDefer(const struct FM_TaskStanding *standing);

#endif
