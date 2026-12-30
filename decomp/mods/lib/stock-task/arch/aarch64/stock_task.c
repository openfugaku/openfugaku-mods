/* A thread made with tx_thread_create is not in the firmware's task table, and stock's allocator, wait and
 * request calls refuse such a thread (the allocator's lock loops forever on the X-E5 1.12; a request
 * to the storage task needs the caller's task id to wait for the result). stock_task_create registers
 * the thread: its id (1 to 300) picks a task object in stock's static pool, so no allocation is
 * needed, and the firmware then runs the entry like any stock task. The ids come from the target
 * (first_task_id to last_task_id), a range that is free in the live task table of a camera in REC (2 to
 * 35 on the X-E5 1.12; ids 36 to 85 and most higher ids are taken, id 1 too). A taken id is skipped.
 *
 * Created the way stock creates its own tasks: stopped, then confined to the target's cores, given the
 * message queue stock gives nearly every task under its id, and started. Called from a stock task
 * context only (the create checks the running context). The caller keeps `stack` until
 * x70_stock_task_stop returns. */
#include "x70mod.h"
#include "api.h"
#include "stock_task_target.generated.h"

#define TASK_DESCRIPTOR_BYTES 0x30u
#define FLAG_NONE 0u   /* created stopped: the caller sets the cores, then starts it, as stock does */
#define STATUS_ID_IN_USE (-41)   /* stock create: the table entry of this id is taken */

struct stock_task_descriptor {
    unsigned int flags, pad0;
    unsigned long long argument;      /* +0x08: passed to entry in x0 */
    void (*entry)(unsigned long long);/* +0x10 */
    unsigned int priority, pad1;      /* +0x18: 1..31 */
    unsigned long long stack_bytes;   /* +0x20: at least 200 */
    void *stack;                      /* +0x28: 0 lets stock allocate */
};
_Static_assert(sizeof(struct stock_task_descriptor) == TASK_DESCRIPTOR_BYTES, "descriptor layout");

/* Every body that links this names the routines stock_task_* in its ledger (the X-E5 and X-M5 by
 * their own analysis, the X-S20 as aliases of its RTOS names). Bodies whose RTOS-name task creation
 * makes the event flag of the id first (the X-H2S and X-T5 call rtos_kernel_event_flag_create before
 * cre_tsk) need that step stated here when they link this library. */
static const int queue_shape[2] = { 16, 32 };   /* messages, bytes each */

/* Starts the entry as a stock task and returns its id (positive), or a negative status. */
int x70_stock_task_start(void (*entry)(unsigned long long), unsigned long long argument,
                         void *stack, unsigned int stack_bytes, unsigned int priority)
{
    struct stock_task_descriptor descriptor = { FLAG_NONE, 0, argument, entry, priority, 0,
                                                stack_bytes, stack };
    unsigned int id;
    int status = STATUS_ID_IN_USE;
    for (id = STOCK_TASK_FIRST_TASK_ID; id <= STOCK_TASK_LAST_TASK_ID; id++) {
        status = stock_task_create((int)id, &descriptor);
        if (status == STATUS_ID_IN_USE) continue;
        if (status) return status;
        /* Like stock: the UI and storage tasks run on core 0 only. */
        status = stock_task_set_cores((int)id, STOCK_TASK_TASK_CORE_MASK);
        /* Stock gives 161 of its 173 tasks a queue under their id, the ui and storage tasks among them. */
        if (!status) status = stock_task_queue_create((int)id, queue_shape);
        if (!status) status = stock_task_start((int)id);
        if (status) {
            void *task = stock_task_object((int)id);
            (void)stock_task_queue_delete((int)id);
            if (task) stock_task_delete_object(task);
            return status;
        }
        return (int)id;
    }
    return status;
}

/* Stops and removes the task: the caller makes sure it is parked (waiting for work). */
void x70_stock_task_stop(int id)
{
    void *task = stock_task_object(id);
    if (!task) return;
    (void)tx_thread_terminate(task);
    (void)stock_task_queue_delete(id);
    stock_task_delete_object(task);
}
