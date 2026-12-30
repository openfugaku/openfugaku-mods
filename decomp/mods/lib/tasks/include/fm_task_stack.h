#ifndef FM_TASK_STACK_H
#define FM_TASK_STACK_H

/* Synchronous low-level switch for a caller that already owns a stack.
 * The provider rounds the top down to ABI alignment and restores the original
 * stack on return. The task service's checked borrowed-stack operation also
 * manages the scheduler bounds on kernels that require explicit binding. */
void FM_Tasks_callOnStack(void *stack_top, void (*function)(void *), void *context);

#endif
