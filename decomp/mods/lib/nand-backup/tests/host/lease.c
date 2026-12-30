/* The block lease across a backup's end and TEARDOWN's stop, on the real
 * backup.c and blocks.c, with explicit SD card, NAND, allocator and stop
 * boundaries. The stop is the callback the backup registered. */
#include <assert.h>
#include "../../backup.c"
#include "../../blocks.c"
const char fujimod_body[] = "X70";
static int remaining, released, abandoned, reads, writes, dma, reserved, freed;
static unsigned char buffer[FM_NAND_BLOCK_BYTES] __attribute__((aligned(64)));
static struct FM_CardioJob *pending;
static int (*stop_callback)(void *);
static int stop_at_reserve, stop_at_read, stop_result = -1;
static void defer(struct FM_CardioJob *job) { pending = job; job->state = FM_CARDIO_BUSY; remaining = 3; }
static void accept_write(struct FM_CardioJob *job, char *data, int size)
{
    assert(data == (char *)buffer && size >= (int)sizeof buffer - 1 && size <= (int)sizeof buffer);
    assert(block_holder == FM_NAND_JOB_BACKUP);
    job->buffer = data;
    ++writes;
}
#include "stream.h"
int FM_Cardio_busy(void) {
    if (pending && remaining > 0 && !--remaining) {
        finish_request(pending, 0);
        pending = 0;
    }
    return pending != 0;
}
/* 1 while stock may still read a buffer it was handed: the test says when it lets go. */
int FM_Cardio_transferPending(void) { return dma; }
int FM_Cardio_ready(void) { return 1; }
void FM_Cardio_abandon(struct FM_CardioJob *job) { assert(job == pending); pending = 0; job->state = FM_CARDIO_FAILED; ++abandoned; }
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern, struct FM_CardioEntry *entries, int capacity) {
    (void)folder; (void)pattern; (void)entries; assert(capacity == 999); job->op = FM_CARDIO_LIST; job->count = 0; defer(job); return 0;
}
void *x70_malloc(unsigned int size) { return malloc(size); }
void x70_free(void *data) { free(data); }
int (FM_Caches_transfer)(const void *data, unsigned int size, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags) { (void)data; (void)size; (void)kind; (void)flags; return 1; }
int x70_lifetime_stopping(void) { return 0; }
/* The real stop callback is kept, so a test runs it at any boundary. */
int x70_lifetime_hold(int (*stop)(void *), void *context) { assert(!context && !stop_callback); stop_callback = stop; return 1; }
void x70_lifetime_release(int handle) { assert(handle == 1); stop_callback = 0; ++released; }
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*fn)(void)) { assert(!id && ms == 10 && fn == FM_NandBackup_step); timer->running = 1; return 0; }
/* Each read starts the driver for itself and shuts it down again. */
static int nand_up;
void nand_shutdown_driver(void) { assert(nand_up); nand_up = 0; }
int nand_driver_initialized(void) { return nand_up; }
int nand_initialize_driver(int *request) { (void)request; assert(!nand_up); nand_up = 1; return 0; }
static int geometry_reads;
unsigned int nand_get_block_count(void) { ++geometry_reads; return 2; }
unsigned int nand_get_pages_per_block(void) { return 64; }
unsigned int nand_get_page_size(void) { return 2048; }
/* TEARDOWN asks the backup to stop at this boundary, inside a step. */
static void stop_here(int *at) {
    if (*at && stop_callback) {
        *at = 0;
        stop_result = stop_callback(0);
    }
}
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment) {
    assert(bytes == sizeof buffer && alignment == 64 && !reserved);
    stop_here(&stop_at_reserve);
    reserved = 1;
    return buffer;
}
void x70_spare_memory_return_stock(void *data) { assert(data == buffer && reserved); reserved = 0; ++freed; }
int nand_read_physical_blocks_with_spare_request(unsigned int *request) {
    assert(nand_up && request[0] == (unsigned int)reads && request[2] == (unsigned int)(unsigned long)buffer);
    stop_here(&stop_at_read);
    memset(buffer, ++reads, sizeof buffer);
    return 0;
}
static void run(int steps) { while (steps-- > 0 && backup_phase != BACKUP_IDLE) FM_NandBackup_step(); }
/* The first block's write is in flight. */
static void first_write(void) {
    while (!writes) FM_NandBackup_step();
    assert(pending == &backup_job && reserved && backup_job.buffer == (char *)buffer && buffer[0] == 1);
}
/* No job gets a quarantined buffer, the timer keeps it, and stock's late read
 * still finds the first block's bytes; once stock lets go the next step frees
 * it and another job can take it. */
static void quarantine_holds_until_stock_lets_go(void) {
    assert(FM_NandBlocks_quarantined() && reserved && !freed);
    assert(!backup_workspace);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_BUSY);
    assert(!FM_NandBlocks_data(FM_NAND_JOB_BLOCKS) && !FM_NandBlocks_data(FM_NAND_JOB_BACKUP));
    for (int i = 0; i < 100; ++i) FM_NandBackup_step();
    assert(FM_NandBlocks_quarantined() && reserved && buffer[0] == 1);
    dma = 0;
    FM_NandBackup_step();
    assert(!FM_NandBlocks_quarantined() && !reserved && freed == 1);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == 1);
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
}
int main(int argc, char **argv) {
    int scenario = argc > 1 ? atoi(argv[1]) : 0;
    int (*stop)(void *);
    assert(FM_NandBackup_start(0) == 0);
    stop = stop_callback;
    assert(stop);
    switch (scenario) {
    case 0:
        /* The first write never calls back: the backup abandons it after 60 s
         * while stock still holds it. */
        first_write();
        remaining = -1;
        dma = 1;
        run(6100);
        assert(backup_phase == BACKUP_IDLE && abandoned == 1);
        assert(FM_NandBackup_progress.result == FM_NAND_SD_CARD && released == 1);
        quarantine_holds_until_stock_lets_go();
        break;
    case 1:
        /* The cardio watchdog fails the write while stock still holds it. */
        first_write();
        dma = 1;
        pending->state = FM_CARDIO_FAILED;
        pending = 0;
        run(10);
        assert(backup_phase == BACKUP_IDLE && !abandoned && FM_NandBackup_progress.result == FM_NAND_SD_CARD);
        quarantine_holds_until_stock_lets_go();
        break;
    case 2:
        /* A new backup after a timeout, while the last one's buffer is
         * quarantined: it cannot claim the NAND, does not start, and ends IN_USE. */
        first_write();
        remaining = -1;
        dma = 1;
        run(6100);
        assert(FM_NandBlocks_quarantined());
        writes = reads = 0;
        geometry_reads = 0;
        assert(FM_NandBackup_start(0) == FM_NAND_IN_USE);
        assert(backup_phase == BACKUP_IDLE && FM_NandBackup_progress.result == FM_NAND_IN_USE);
        assert(!reads && !writes && !geometry_reads && released == 2);
        quarantine_holds_until_stock_lets_go();
        break;
    case 3:
        /* TEARDOWN stops while the step reserves the buffer: BUSY, the step
         * goes on with the buffer it reserved, and a later stop with no card
         * job in flight cancels and frees it. */
        stop_at_reserve = 1;
        first_write();
        assert(stop_result == X70_LIFETIME_BUSY && reads == 1 && block_holder == FM_NAND_JOB_BACKUP);
        assert(stop(0) == X70_LIFETIME_BUSY);   /* the write is in flight */
        while (backup_job.state == FM_CARDIO_BUSY) (void)FM_Cardio_busy();
        assert(stop(0) == X70_LIFETIME_BUSY && backup_phase == BACKUP_CLOSE);
        assert(stop(0) == X70_LIFETIME_BUSY && reserved && !released);
        while (backup_job.state == FM_CARDIO_BUSY) (void)FM_Cardio_busy();
        assert(stop(0) == 0 && closes == 1);
        assert(backup_phase == BACKUP_IDLE && FM_NandBackup_progress.result == FM_NAND_CANCELED);
        assert(!block_holder && !reserved && freed == 1 && released == 1);
        break;
    case 4:
        /* TEARDOWN stops while the step reads NAND into the buffer. */
        stop_at_read = 1;
        first_write();
        assert(stop_result == X70_LIFETIME_BUSY && block_holder == FM_NAND_JOB_BACKUP);
        run(100);
        assert(FM_NandBackup_progress.result == FM_NAND_OK && reads == 2 && writes == 2);
        assert(!block_holder && !reserved && released == 1);
        break;
    case 5:
        /* TEARDOWN stops after the watchdog failed a write stock still holds:
         * the buffer is quarantined, not freed. */
        first_write();
        dma = 1;
        pending->state = FM_CARDIO_FAILED;
        pending = 0;
        assert(stop(0) == 0);
        assert(backup_phase == BACKUP_IDLE && FM_NandBackup_progress.result == FM_NAND_CANCELED && released == 1);
        quarantine_holds_until_stock_lets_go();
        break;
    case 6:
        /* A backup that succeeds frees its buffer at once, even while another
         * card transfer is in flight, and a stop after its end changes nothing. */
        dma = 1;
        run(100);
        assert(FM_NandBackup_progress.result == FM_NAND_OK && reads == 2 && writes == 2);
        assert(!block_holder && !reserved && freed == 1 && released == 1);
        assert(stop(0) == 0 && FM_NandBackup_progress.result == FM_NAND_OK);
        break;
    case 7:
        /* A start while another job (a stage-1 read) holds the NAND reads no
         * geometry and does not start; once it lets go, a start runs. */
        run(100);
        assert(FM_NandBackup_progress.result == FM_NAND_OK && !block_holder);
        assert(FM_NandBlocks_claim(FM_NAND_JOB_BLOCKS) == 1);
        geometry_reads = 0;
        assert(FM_NandBackup_start(0) == FM_NAND_IN_USE);
        assert(!geometry_reads && FM_NandBackup_progress.result == FM_NAND_IN_USE);
        assert(block_holder == FM_NAND_JOB_BLOCKS);
        FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
        assert(!block_holder);
        reads = writes = 0;
        assert(FM_NandBackup_start(0) == 0 && geometry_reads == 1 && !block_holder);
        run(100);
        assert(FM_NandBackup_progress.result == FM_NAND_OK && !block_holder && !reserved);
        break;
    default:
        return 2;
    }
    return 0;
}
