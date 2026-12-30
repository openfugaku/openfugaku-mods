#ifndef FM_TASKS_PROVIDER_H
#define FM_TASKS_PROVIDER_H

#include "../fm_tasks.h"

typedef void (*FM_TasksTimerCallback)(void *context);

/* The body's wiring gives the service lifetime's holder: a resource the
 * holder registers is stopped before the region is freed, and stop returns
 * zero once stopped or nonzero while the resource cannot stop yet. */
struct FM_TasksHolder {
    int (*hold)(int (*stop)(void *context), void *context);
    void (*release)(int handle);
};

void FM_Tasks_setHolder(const struct FM_TasksHolder *holder);
/* The interface hands the holder down; a provider registers what it starts
 * through its own copy, so it never links back to the interface. */
void FM_Tasks_providerSetHolder(const struct FM_TasksHolder *holder);
int FM_Tasks_providerAcquire(int (*stop)(void *context), void *context);
void FM_Tasks_providerRelease(int handle);
/* Provider helpers: register a started resource, or 0 when the wiring
 * installed no holder (nothing starts then). */
int FM_Tasks_acquire(int (*stop)(void *context), void *context);
void FM_Tasks_release(int handle);

struct FM_TasksCapabilities FM_Tasks_providerCapabilities(void);
FM_TaskId FM_Tasks_providerStart(const struct FM_TaskConfig *config);
bool FM_Tasks_providerPark(FM_TaskId task, uint32_t milliseconds);
bool FM_Tasks_providerWake(FM_TaskId task);
bool FM_Tasks_providerStop(FM_TaskId task);
bool FM_Tasks_providerOnUi(FM_TaskFunction function, void *context);
FM_TimerId FM_Tasks_providerAfter(uint32_t milliseconds,
                                  FM_TasksTimerCallback callback, void *context,
                                  bool repeat);
bool FM_Tasks_providerCancel(FM_TimerId timer);
bool FM_Tasks_providerOnStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                              void *context);
/* For trace writers running with interrupts masked. Zero outside a task. */
unsigned int FM_Tasks_providerNative(unsigned int *processor);
bool FM_Tasks_providerCurrent(struct FM_TaskRunning *out);
uint32_t FM_Tasks_providerCore(void);
bool FM_Tasks_providerDefer(struct FM_TaskStanding *standing);
void FM_Tasks_providerEndDefer(const struct FM_TaskStanding *standing);

/* EXR II: whether this body's half (exr2/priority or exr2/fixed-priority)
 * can lower the caller's priority for FM_Tasks_providerDefer. */
bool FM_TasksExr2Priority_present(void);

/* Serialize the provider's shared state. The section is bounded and cannot
 * schedule. */
unsigned int FM_Tasks_providerEnter(void);
void FM_Tasks_providerLeave(unsigned int token);

#endif
