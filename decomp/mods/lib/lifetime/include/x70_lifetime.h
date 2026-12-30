/* x70_lifetime.h: everything a mod starts in stock state, recorded so the
 * runtime TEARDOWN operation stops it (decomp/mods/README.md, "Teardown").
 *
 * Mods and libraries never call the stock timer, task or stock-store
 * primitives directly; mod.py fails a build that does. They use these
 * helpers, which register each started resource in one registry. TEARDOWN
 * (lib/runtime.S) drains asynchronous owners before every X70_FINI, then
 * x70_lifetime_teardown(), which
 * stops the registered resources newest first. A region is idle, and the
 * installer frees it, only when no hook word, held resource or stock store
 * remains.
 */
#ifndef X70_LIFETIME_H
#define X70_LIFETIME_H

#include "fm_lifetime_drain.h"
#include "fm_lifetime_heap.h"
#include "fm_lifetime_timer.h"

#if !defined(A7_CARD_TARGET) && !defined(__aarch64__)
#include "platform/boot/loadtest.h"
#include "platform/osal/dispatch_task_lifecycle.h"
#endif

/* A stop callback returns 0 once its resource has stopped, or
 * X70_LIFETIME_BUSY when it cannot stop yet (a task between safe points);
 * TEARDOWN keeps that entry and the installer repeats TEARDOWN. */
#define X70_LIFETIME_BUSY 1
#define X70_LIFETIME_STOPPING (-16)  /* refused: teardown has started */
#define X70_LIFETIME_FULL (-28)      /* refused: the registry is full */

/* Drain before finis, timer cancellation, stock-store restoration or hook
 * rollback. Callbacks may schedule asynchronous cleanup while services still
 * run. Zero means drained; nonzero retains the whole region. Register caller
 * storage once during initialization and keep it for the region's lifetime. */
unsigned int x70_lifetime_quiesce(void);
/* Register a started resource; returns a handle > 0, or a negative refusal
 * (start nothing then). */
int x70_lifetime_hold(x70_lifetime_stop stop, void *context);
/* The resource ended by itself; its entry is dropped. */
void x70_lifetime_release(int handle);
/* Resources and stock stores still held. */
unsigned int x70_lifetime_live(void);
/* Held entries that refer into [start, start + bytes) through either alias:
 * their stop callback or context lies there, or a stock store wrote a value
 * that points there. A loadable extension unloads only at zero. */
unsigned int x70_lifetime_held_in(const void *start, unsigned int bytes);
/* TEARDOWN: stop every held resource newest first. Heap blocks are freed
 * only when nothing else is held and hooks_stock (every hook word restored);
 * returns the resources still held, counting heap blocks only then. */
unsigned int x70_lifetime_teardown(unsigned int hooks_stock);

/* Store value into a stock word and record the word's previous value;
 * TEARDOWN restores it while the word still holds the last value stored
 * here. Use for every region pointer (or other value that must not outlive
 * the mod) written into stock data at run time. Returns 0, or a negative
 * refusal (nothing stored). */
int x70_stock_store(volatile void *address, unsigned int value);

/* Cancel a timer stock started and owns (its handle in stock state). Nothing
 * of the region's is registered, so TEARDOWN has nothing to stop. */
int x70_timer_cancel_stock(int handle);

/* Stock tasks. The task body calls x70_task_sleep or x70_task_wait at its
 * safe points (between units of work, never inside one); TEARDOWN deletes a
 * task only while it is parked at one, and reports it busy otherwise.
 * This is the fixed-channel binding only; automatic-id tasks are the
 * lib/tasks interface. The X-Processor Pro and AArch64 bodies have no
 * fixed-channel binding. */
#if !defined(A7_CARD_TARGET) && !defined(__aarch64__)
struct x70_task {
    int id;
    int hold;
    volatile unsigned int parked;
    void (*destroy)(unsigned int id);    /* the stock delete for this kind of task */
};
/* A fixed-channel task (dispatch_create_task); the kernel owns its stack. */
int x70_task_create(struct x70_task *task, const struct loadtest_task_configuration *configuration);
/* For task helpers in other libraries: register a task about to start, which
 * TEARDOWN deletes with destroy(id) while parked. Returns the hold, or a
 * negative refusal (start nothing then). On a failed start, call
 * x70_task_abandon. */
int x70_task_hold(struct x70_task *task, void (*destroy)(unsigned int id));
void x70_task_abandon(struct x70_task *task);
/* Delete a held task now if it is parked at a safe point: 0 when deleted (or
 * never started), X70_LIFETIME_BUSY while it runs. A loadable extension's
 * fini stops its tasks this way. */
int x70_task_stop(struct x70_task *task);
/* Safe points: sleep for ticks, or until signaled. */
void x70_task_sleep(struct x70_task *task, unsigned int ticks);
void x70_task_wait(struct x70_task *task);
/* Wake a task parked in x70_task_wait. A signal sent before the wait is
 * kept, so the next wait returns at once. Nothing for a task not started. */
void x70_task_signal(struct x70_task *task);
#endif

#endif
