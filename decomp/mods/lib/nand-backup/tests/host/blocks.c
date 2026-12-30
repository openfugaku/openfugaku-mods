/* lib/nand-backup's block buffer owner rules, on the real blocks.c. */
#include <assert.h>
#include <stdlib.h>
#include "../../blocks.c"
const char fujimod_body[] = "X70";
static unsigned char storage[FM_NAND_BLOCK_BYTES] __attribute__((aligned(64)));
static int reserved, refuse;
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment) {
    assert(bytes == FM_NAND_BLOCK_BYTES && alignment == 64 && !reserved);
    if (refuse) return 0;
    reserved = 1;
    return storage;
}
void x70_spare_memory_return_stock(void *data) { assert(data == storage && reserved); reserved = 0; }
static int nand_up, starts;
int nand_driver_initialized(void) { return nand_up; }
int nand_initialize_driver(int *request) { (void)request; assert(!nand_up); nand_up = 1; ++starts; return 0; }
int nand_read_physical_blocks_with_spare_request(unsigned int *request) { (void)request; return 0; }
void nand_shutdown_driver(void) { assert(nand_up); nand_up = 0; }
unsigned int nand_get_block_count(void) { return 2; }
unsigned int nand_get_pages_per_block(void) { return 64; }
unsigned int nand_get_page_size(void) { return 2048; }
int main(void) {
    /* The driver is the caller's only when its own call started it: one that
     * is already up belongs to a stock request, and is left alone. */
    nand_up = 1;
    assert(FM_NandBlocks_driverUp() == FM_NAND_BUSY && nand_up && !starts);
    nand_up = 0;
    assert(FM_NandBlocks_driverUp() == 1 && nand_up && starts == 1);
    FM_NandBlocks_driverDown();
    assert(!nand_up);
    /* A backup holds it: an install and a state read get BUSY and nothing. */
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == 1 && reserved);
    assert(FM_NandBlocks_data(FM_NAND_JOB_BACKUP) == storage);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_BUSY);
    assert(!FM_NandBlocks_data(FM_NAND_JOB_BLOCKS));
    /* Only the holder releases: the refused job's release leaves it. */
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    assert(reserved && FM_NandBlocks_data(FM_NAND_JOB_BACKUP) == storage);
    /* The same kind of job twice: the second waits too. */
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == FM_NAND_BUSY);
    FM_NandBlocks_release(FM_NAND_JOB_BACKUP);
    assert(!reserved && !FM_NandBlocks_data(FM_NAND_JOB_BACKUP));
    /* Released: the install takes it, and two installs never share it. */
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == 1);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_BUSY);
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    /* A refused reservation leaves the buffer free. */
    refuse = 1;
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_MEMORY);
    refuse = 0;
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == 1);
    FM_NandBlocks_release(FM_NAND_JOB_BACKUP);
    assert(FM_NandBlocks_acquire(0) == FM_NAND_ARGUMENT && !reserved);
    /* QUARANTINE: the holder's buffer goes to no job, stays reserved, and every
     * acquire waits until it is released as QUARANTINE. */
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_QUARANTINE) == FM_NAND_ARGUMENT && !reserved);
    assert(!FM_NandBlocks_quarantine(FM_NAND_JOB_BACKUP) && !FM_NandBlocks_quarantined());
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == 1);
    assert(!FM_NandBlocks_quarantine(FM_NAND_JOB_BLOCKS));
    assert(FM_NandBlocks_quarantine(FM_NAND_JOB_BACKUP) && FM_NandBlocks_quarantined() && reserved);
    assert(!FM_NandBlocks_data(FM_NAND_JOB_BACKUP) && !FM_NandBlocks_data(FM_NAND_JOB_QUARANTINE));
    FM_NandBlocks_release(FM_NAND_JOB_BACKUP);
    assert(FM_NandBlocks_quarantined() && reserved);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == FM_NAND_BUSY);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_BUSY);
    FM_NandBlocks_release(FM_NAND_JOB_QUARANTINE);
    assert(!FM_NandBlocks_quarantined() && !reserved);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == 1);
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    return 0;
}
