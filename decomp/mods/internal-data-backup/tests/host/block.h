#ifndef INTERNAL_BACKUP_HOST_BLOCK_H
#define INTERNAL_BACKUP_HOST_BLOCK_H

/* What a body's block source stands on. heap.c is a fake native heap under xpp/block_heap.c. lease.c is the real
 * X-Processor 4 allocator (lib/memory/xp4) over fake spare memory, under xpp/block_lease.c. Either holds one block. */
char *block_address(void);       /* where the job's block must be */
void block_refuse(int refuse);   /* another user takes, or gives back, the room for a block */
int block_held(void);            /* whether the job's block is still taken */

/* job.c: a block was handed to the job, or came back from it. */
void block_taken(void);
void block_released(void);
void block_cleaned(const void *storage, unsigned int bytes);     /* these lines went from the cache to memory */

#endif
