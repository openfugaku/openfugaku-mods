/* The block buffer NAND block jobs share, and the stock block reader. */
#include <string.h>
#include "x70mod.h"
#include "x70_spare_memory.h"
#include "api.h"
#include "fm_nand_backup.h"

/* Borrowed from memory stock lends (x70_spare_memory_borrow_stock), held only
 * while a job runs, and left out of the memory plan: a 128 KiB block beside
 * every always-held buffer does not fit X70's spare ranges. A refusal fails
 * the job with FM_NAND_MEMORY. Stock image memory does not serve here: the
 * stock SET-UP menu shuts the recording system down and deletes its memory
 * groups, so every reservation fails on the page that starts these jobs. The
 * stock page and block transfers use their DMA paths only for 64-byte aligned
 * buffers; an unaligned buffer falls back to a 512-byte PIO sequence meant for
 * the smaller page geometry. */
/* Both words are uncached (X70_SHARED): a job may run on either core, and the
 * EXR II's private caches are not coherent (lib/caches), so a cached copy
 * could show one core a stale holder or pointer. lib/cardio keeps its bank
 * states the same way. */
X70_SHARED static unsigned char *volatile block_data;
/* The FM_NAND_JOB_* that holds block_data, QUARANTINE while a card write of an
 * ended job may still read it, or 0. A job claims it before reserving, so two
 * tasks never both take the buffer. */
X70_SHARED static volatile int block_holder;

/* A job's own number: positive, and not QUARANTINE, which no job holds. */
static int job_number(int job)
{
    return job > 0 && job != FM_NAND_JOB_QUARANTINE;
}

int FM_NandBlocks_acquire(int job)
{
    unsigned char *data;
    if (!job_number(job))
        return FM_NAND_ARGUMENT;
    if (!__sync_bool_compare_and_swap(&block_holder, 0, job))
        return FM_NAND_BUSY;
    data = x70_spare_memory_borrow_stock(FM_NAND_BLOCK_BYTES, 64);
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

/* `job` may be QUARANTINE: its caller has seen stock let go of the buffer. */
void FM_NandBlocks_release(int job)
{
    unsigned char *data;
    if (job <= 0 || block_holder != job)
        return;
    data = block_data;
    block_data = 0;
    if (data)
        x70_spare_memory_return_stock(data);
    __sync_lock_release(&block_holder);
}

unsigned char *FM_NandBlocks_data(int job)
{
    return job_number(job) && block_holder == job ? block_data : 0;
}

/* Stock starts the driver for each internal flash request it serves and shuts
 * it down when the request ends. A start takes stock's NAND operation lock
 * and the shutdown gives it back, so while this call's start stands every
 * stock request waits in its own start. A driver that is already up is
 * stock's: its request is in flight on the controller and ends with a
 * shutdown, so nothing here may use it. */
int FM_NandBlocks_driverUp(void)
{
    int request[2];
    if (nand_driver_initialized() == 1)
        return FM_NAND_BUSY;
    request[0] = 1;
    request[1] = 2000;
    return nand_initialize_driver(request) == 0 ? 1 : FM_NAND_NO_DRIVER;
}

/* Neither read asks for spare bytes; ecc 1 fails on pages the installer
 * never programmed. */
int FM_NandBlocks_read(unsigned int block, unsigned char *data, unsigned int ecc)
{
    unsigned int request[6];
    request[0] = block;
    request[1] = 1;
    request[2] = (unsigned int)data;
    request[3] = 0;
    request[4] = ecc;
    request[5] = 0;
    return nand_read_physical_blocks_with_spare_request(request);
}

void FM_NandBlocks_driverDown(void)
{
    nand_shutdown_driver();
}

uint64_t FM_NandBlocks_flashSize(void)
{
    unsigned int blocks = nand_get_block_count();
    unsigned int pages_per_block = nand_get_pages_per_block();
    unsigned int page_bytes = nand_get_page_size();
    if (!blocks || !pages_per_block || pages_per_block * page_bytes != FM_NAND_BLOCK_BYTES)
        return 0;
    return (uint64_t)blocks * FM_NAND_BLOCK_BYTES;
}

int FM_NandBlocks_readRange(uint64_t offset, unsigned int length, unsigned char *data,
                            int *raw_fallback)
{
    int status;
    if (raw_fallback)
        *raw_fallback = 0;
    if (!data || length != FM_NAND_BLOCK_BYTES || (offset % FM_NAND_BLOCK_BYTES) != 0)
        return -1;
    status = FM_NandBlocks_read((unsigned int)(offset / FM_NAND_BLOCK_BYTES), data, 1);
    if (status != 0) {
        if (raw_fallback)
            *raw_fallback = 1;
        status = FM_NandBlocks_read((unsigned int)(offset / FM_NAND_BLOCK_BYTES), data, 0);
    }
    return status;
}
