#ifndef FM_REC_BUFFERS_H
#define FM_REC_BUFFERS_H

#include "x70_record_memory.h"

/* One zero-initialized pool per delivery worker. Task context, single owner.
 * A group reset fences the leased addresses until outstanding users drain. */
struct FM_RecBuffers {
    struct x70_record_memory slots[2];
    unsigned count, generation, active;
};

/* Nonblocking, all or nothing. Request 1 or 2 buffers of 1..2 MiB + 64 bytes
 * each. Even on failure, call release before discarding or reusing the pool. */
int FM_RecBuffers_acquire(struct FM_RecBuffers *pool, unsigned count, unsigned bytes);

/* Revalidate before each use. Returns a 64-byte-aligned uncached pointer
 * or null. On loss of ownership or a transition, stop and drain. */
void *FM_RecBuffers_data(struct FM_RecBuffers *pool, unsigned index);

/* After draining all jobs, including network sends. 1 clean (also empty),
 * 0 pending: retain the pool and retry release. */
int FM_RecBuffers_release(struct FM_RecBuffers *pool);

#endif
