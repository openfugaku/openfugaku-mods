#ifndef FM_NET_WORKER_H
#define FM_NET_WORKER_H

/* The mod worker task.  Blocking resolver, TLS and HTTP work belongs on it;
 * the caller starts it once and submits one job at a time.  A job return value
 * is kept for fm_net_worker_last_result().
 */
typedef int (*fm_net_worker_job)(void *context);

/* The worker's stack. The Mbed TLS 1.3 handshake exceeds 16 KiB of stack while
 * it verifies the server chain; the job stalls mid-handshake at 0x4000. */
#define FM_NET_WORKER_STACK 0x6000
/* Kept of that stack for the worker's own frames above a job (worker_entry,
 * fm_net_worker_poll). */
#define FM_NET_WORKER_OWN_BYTES 0x200
/* Every function submitted as a job is declared with this in the source that
 * defines it. The worker calls a job through a pointer, which the build's
 * stack check (lib/stack-budget) does not follow, so the declaration makes
 * the job a root of its own: its deepest direct call path must fit the
 * worker's stack less the worker's own frames and the 1 KiB kept for stock.
 * That source includes fm_stack_budget.h itself. */
#define FM_NET_WORKER_JOB(function) \
    FM_STACK_TASK(function, FM_NET_WORKER_STACK - FM_NET_WORKER_OWN_BYTES)

int fm_net_worker_start(void);
#if defined(XPP_TARGET) || defined(XP4_TARGET)
/* Poll after callers stop submitting. Returns nonzero until the task is gone. */
int fm_net_worker_stop(void);
#endif
int fm_net_worker_submit(fm_net_worker_job job, void *context);

/* Passive waits must never reset the photographer's Auto Power Off countdown. */
int FM_NetWorker_submitPassive(fm_net_worker_job job, void *context);

/* Run one pending job on the calling thread.  Returns 1 when a job ran and 0
 * when none was pending.  The worker task calls this between sleeps; tests
 * call it directly.
 */
int fm_net_worker_poll(void);

int fm_net_worker_busy(void);
int fm_net_worker_last_result(void);

/* The two stock task channels lib/net-platform's NuttX tasks (the NTP
 * daemon) take on this body: channels stock never creates, like the worker's
 * (tools/bringup/mod_target.py, NUTTX_TASK_CHANNELS). The target header is
 * generated for this resident library, not for extension-only ones. */
extern const unsigned short fm_net_worker_nuttx_task_channels[2];

#endif /* FM_NET_WORKER_H */
