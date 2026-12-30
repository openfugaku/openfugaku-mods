/* X-Processor 5 tasks.
 *
 * A function for the UI task: stock's UI task takes its work as UI messages
 * (a code and an argument). UI_EVENT_SEND is stock's own sender of one to
 * that task's queue, and UI_EVENT_POST_CODE is a code stock gives no
 * meaning. The input provider hands every UI message below its key limit to
 * the key filter chain on the UI task before stock reads it; a filter of
 * this file's takes this file's message back there, runs the function that
 * has waited longest and keeps the message from stock.
 *
 * The chain runs its newest filter first, and this file registers its
 * filter with the first function posted: a filter registered later that
 * takes every message while it is active would hold posted functions back.
 *
 * Parking: only the running task, for a time, with stock's task delay.
 * A larger stack: see FM_Tasks_providerOnStack.
 * Nothing here has run on a camera. */
#include "../../include/target/fm_tasks_provider.h"
#include "fm_input.h"
#include "posts.h"
#include "tasks_xp5_stock_target.generated.h"
#include "../../include/fm_task_stack.h"

typedef int (*ui_event_send_fn)(uint32_t code, uint32_t argument);
typedef int (*task_delay_fn)(uint32_t milliseconds);
typedef uint32_t (*task_current_fn)(void);

enum {
    /* The argument of this file's UI messages: a message with the code and
     * another argument is not this file's, and passes. */
    POST_ARGUMENT = 'F' | 'M' << 8 | 'u' << 16 | 'i' << 24,
};

/* For checks and emulator runs: functions posted, run on the UI task, and
 * refused because FM_TASKS_XP5_POSTS waited or stock's queue was full. */
struct FM_TasksXp5State {
    uint32_t posted, ran, refused;
    /* The task that ran the latest posted function. */
    uint32_t ui_task;
};
struct FM_TasksXp5State FM_TasksXp5_state;

static uint32_t current_task(void)
{
    return ((task_current_fn)(uintptr_t)TASKS_XP5_STOCK_STOCK_TASK_CURRENT)();
}

static struct FM_TasksXp5Posts posts;
static int filter_registered;

static const struct FM_TasksHolder *holder;

void FM_Tasks_providerSetHolder(const struct FM_TasksHolder *value) { holder = value; }
int FM_Tasks_providerAcquire(int (*stop)(void *context), void *context)
{
    (void)stop;
    (void)context;
    return holder && holder->hold ? holder->hold(stop, context) : 0;
}
void FM_Tasks_providerRelease(int handle)
{
    if (handle > 0 && holder && holder->release) holder->release(handle);
}

struct FM_TasksCapabilities FM_Tasks_providerCapabilities(void)
{
    struct FM_TasksCapabilities capabilities = {0};
    capabilities.current = 1;
    capabilities.onUi = 1;
    capabilities.park = 1;
    capabilities.stack = 1;
    return capabilities;
}
FM_TaskId FM_Tasks_providerStart(const struct FM_TaskConfig *config)
{
    (void)config;
    return 0;
}
/* The running task for a time; no wake is located, so a park without a
 * time, or of another task, is refused. Stock's delay takes milliseconds,
 * and the kernel routine under it waits for the ticks they come to, rounded
 * up, and one more: a park of 10 ms ends at the second tick from now, 10 to
 * 20 ms later. */
bool FM_Tasks_providerPark(FM_TaskId task, uint32_t milliseconds)
{
    if (!milliseconds || task != current_task())
        return false;
    return !((task_delay_fn)(uintptr_t)TASKS_XP5_STOCK_STOCK_TASK_DELAY)(milliseconds);
}
bool FM_Tasks_providerWake(FM_TaskId task) { (void)task; return false; }
bool FM_Tasks_providerStop(FM_TaskId task) { (void)task; return false; }
static int post_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    struct FM_TasksXp5Post post;
    unsigned int token;
    int waiting;
    if (code != TASKS_XP5_STOCK_UI_EVENT_POST_CODE || operation != (unsigned int)POST_ARGUMENT ||
        phase != FM_INPUT_KEY_PRESS)
        return 0;
    token = FM_Tasks_providerEnter();
    waiting = FM_TasksXp5Posts_take(&posts, &post);
    FM_Tasks_providerLeave(token);
    if (waiting) {
        ++FM_TasksXp5_state.ran;
        FM_TasksXp5_state.ui_task = current_task();
        post.function(post.context);
    }
    return 1;
}

bool FM_Tasks_providerOnUi(FM_TaskFunction function, void *context)
{
    unsigned int token = FM_Tasks_providerEnter();
    int refused = 0, registered = filter_registered;
    filter_registered = 1;
    FM_Tasks_providerLeave(token);
    if (!registered && FM_Input_keyFilterRegister(post_filter)) {
        filter_registered = 0;
        ++FM_TasksXp5_state.refused;
        return false;
    }
    token = FM_Tasks_providerEnter();
    refused = FM_TasksXp5Posts_put(&posts, function, context);
    FM_Tasks_providerLeave(token);
    if (!refused && ((ui_event_send_fn)(uintptr_t)TASKS_XP5_STOCK_UI_EVENT_SEND)(
                        TASKS_XP5_STOCK_UI_EVENT_POST_CODE, (uint32_t)POST_ARGUMENT)) {
        token = FM_Tasks_providerEnter();
        FM_TasksXp5Posts_drop(&posts);
        FM_Tasks_providerLeave(token);
        refused = 1;
    }
    if (refused)
        ++FM_TasksXp5_state.refused;
    else
        ++FM_TasksXp5_state.posted;
    return !refused;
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
bool FM_Tasks_providerCancel(FM_TimerId timer) { (void)timer; return false; }
/* The kernel checks at every task switch that the stack pointer it saved
 * for the task lies inside the bounds in the task's record (the record of
 * task n is entry n - 1 of STOCK_TASK_TABLE, STOCK_TASK_ENTRY_BYTES each,
 * with the lowest and the highest stack address at STOCK_TASK_STACK_BOUNDS),
 * and stops the camera when it does not. So the bounds follow the stack:
 * they name the borrowed stack exactly while the task runs on it, and both
 * changes are made with the stack pointer, interrupts masked, so that no
 * switch sees one without the other. */
struct stack_call {
    FM_TaskFunction function;
    void *context;
    unsigned int token;
};

static void on_borrowed_stack(void *opaque)
{
    struct stack_call *call = opaque;
    FM_Tasks_providerLeave(call->token);
    call->function(call->context);
    call->token = FM_Tasks_providerEnter();
}

bool FM_Tasks_providerOnStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                              void *context)
{
    const uint32_t task = current_task();
    volatile uint64_t *bounds;
    struct stack_call call = {function, context, 0};
    uint64_t low, high;
    if (!task || !stack || !stack->base || stack->bytes < 16u || ((uintptr_t)stack->base & 15u))
        return false;
    bounds = (volatile uint64_t *)((uintptr_t)TASKS_XP5_STOCK_STOCK_TASK_TABLE +
                                   (uintptr_t)(task - 1u) * TASKS_XP5_STOCK_STOCK_TASK_ENTRY_BYTES +
                                   TASKS_XP5_STOCK_STOCK_TASK_STACK_BOUNDS);
    call.token = FM_Tasks_providerEnter();
    low = bounds[0];
    high = bounds[1];
    bounds[0] = (uintptr_t)stack->base;
    bounds[1] = (uintptr_t)stack->base + stack->bytes - 1u;
    FM_Tasks_callOnStack((char *)stack->base + stack->bytes, on_borrowed_stack, &call);
    bounds[0] = low;
    bounds[1] = high;
    FM_Tasks_providerLeave(call.token);
    return true;
}

/* X-Processor 5 has four A53 cores; the MPIDR affinity level 0 names the
 * running core. */
uint32_t FM_Tasks_providerCore(void)
{
    unsigned long mpidr;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mpidr));
    return (uint32_t)(mpidr & 0xffu);
}

/* The task is the kernel's identifier of the running one, as
 * stock's own routine answers it (STOCK_TASK_CURRENT). */
bool FM_Tasks_providerCurrent(struct FM_TaskRunning *out)
{
    if (!out) return false;
    out->core = FM_Tasks_providerCore();
    out->task = current_task();
    /* Nothing located here tells a handler from a task, so what stock's
     * routine answers is not offered as the kernel's number. */
    out->native = 0;
    return true;
}

unsigned int FM_Tasks_providerEnter(void)
{
    unsigned long state;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(state) :: "memory");
    return (unsigned int)state;
}
void FM_Tasks_providerLeave(unsigned int state)
{
    __asm__ volatile("msr daif, %0" :: "r"((unsigned long)state) : "memory");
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
