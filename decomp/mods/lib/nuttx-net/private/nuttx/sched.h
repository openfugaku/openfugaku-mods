/* Task and scheduler shims for the one-shot NTP daemon. */
#ifndef NUTTX_NET_NUTTX_SCHED_H
#define NUTTX_NET_NUTTX_SCHED_H

#include <nuttx/config.h>
#include <sys/types.h>
#include <nuttx/queue.h>

typedef int (*main_t)(int argc, FAR char *argv[]);

typedef struct
{
  volatile int count;
} sem_t;

#define SEM_INITIALIZER(count) { (count) }

int sem_wait(FAR sem_t *semaphore);
int sem_post(FAR sem_t *semaphore);

pid_t task_create(FAR const char *name, int priority, int stack_size,
                  main_t entry, FAR char * const argv[]);
int task_delete(pid_t pid);
int kill(pid_t pid, int signal_number);

void sched_lock(void);
void sched_unlock(void);

#endif /* NUTTX_NET_NUTTX_SCHED_H */
