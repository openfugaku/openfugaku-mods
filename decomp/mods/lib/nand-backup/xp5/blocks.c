/* Block buffer lease and serial NOR flash reader for X-Processor 5. */
#include <stdint.h>
#include "x70mod.h"
#include "x70_lifetime.h"
#include "api.h"
#include "fm_nand_backup.h"
#include "nand_backup_target.generated.h"

X70_SHARED static unsigned char *volatile block_data;
X70_SHARED static volatile int block_holder;

static int job_number(int job)
{
    return job > 0 && job != FM_NAND_JOB_QUARANTINE;
}

static unsigned char *alloc_aligned_block(void)
{
    uintptr_t raw = (uintptr_t)x70_malloc(FM_NAND_BLOCK_BYTES + 63u + (unsigned int)sizeof(void *));
    uintptr_t aligned;
    if (!raw)
        return 0;
    aligned = (raw + sizeof(void *) + 63u) & ~(uintptr_t)63u;
    ((void **)aligned)[-1] = (void *)raw;
    return (unsigned char *)aligned;
}

static void free_aligned_block(unsigned char *data)
{
    if (data)
        x70_free(((void **)data)[-1]);
}

int FM_NandBlocks_acquire(int job)
{
    unsigned char *data;
    if (!job_number(job))
        return FM_NAND_ARGUMENT;
    if (!__sync_bool_compare_and_swap(&block_holder, 0, job))
        return FM_NAND_BUSY;
    data = alloc_aligned_block();
    if (!data) {
        __sync_lock_release(&block_holder);
        return FM_NAND_MEMORY;
    }
    block_data = data;
    return 1;
}

int FM_NandBlocks_claim(int job)
{
    if (!job_number(job))
        return FM_NAND_ARGUMENT;
    return __sync_bool_compare_and_swap(&block_holder, 0, job) ? 1 : FM_NAND_BUSY;
}

int FM_NandBlocks_quarantine(int job)
{
    return job_number(job) && __sync_bool_compare_and_swap(&block_holder, job, FM_NAND_JOB_QUARANTINE);
}

int FM_NandBlocks_held(void)
{
    return block_holder != 0;
}

int FM_NandBlocks_quarantined(void)
{
    return block_holder == FM_NAND_JOB_QUARANTINE;
}

void FM_NandBlocks_release(int job)
{
    unsigned char *data;
    if (job <= 0 || block_holder != job)
        return;
    data = block_data;
    block_data = 0;
    free_aligned_block(data);
    __sync_lock_release(&block_holder);
}

unsigned char *FM_NandBlocks_data(int job)
{
    return job_number(job) && block_holder == job ? block_data : 0;
}

/* The NOR window needs no driver and has no other user to wait for. */
int FM_NandBlocks_driverUp(void)
{
    return 1;
}

void FM_NandBlocks_driverDown(void)
{
}

uint64_t FM_NandBlocks_flashSize(void)
{
    return (uint64_t)NAND_BACKUP_NOR_FLASH_SIZE;
}

int FM_NandBlocks_readRange(uint64_t offset, unsigned int length, unsigned char *data,
                            int *raw_fallback)
{
    uint64_t source;
    if (raw_fallback)
        *raw_fallback = 0;
    if (!data || !length || offset > (uint64_t)NAND_BACKUP_NOR_FLASH_SIZE ||
        length > (uint64_t)NAND_BACKUP_NOR_FLASH_SIZE - offset)
        return -1;
    source = (uint64_t)NAND_BACKUP_NOR_FLASH_WINDOW + offset;
    return flash_read(data, source, length, 0);
}
