/* Real backup state machine, explicit deferred SD card and NAND boundaries. */
#include <assert.h>
#include "../../backup.c"
const char fujimod_body[] = "X70";
static int polls, remaining, fail, canceled, released, abandoned, reads, writes, holder, then_ran;
static int refuse_crc_scratch, raw_result, raw_read, crc_cleans, crc_invalidations;
static unsigned char buffer[FM_NAND_BLOCK_BYTES];
static struct FM_CardioJob *pending;
static unsigned int submitted_bytes, file_bytes; /* the write in flight; what the file holds */
/* 23: the image's close stores the new size but the SD card refuses the FAT;
 * 24: the SD card refuses the last byte; 25: no writes at an offset. */
static int size_stored;
static void defer(struct FM_CardioJob *job) { pending = job; job->state = FM_CARDIO_BUSY; remaining = 3; }
/* 8, 9: the install answers BUSY when it is due (stock has the NAND driver
 * up, or another job holds the buffer): for a while, or for good. */
static int install_busy;
/* 13, 14, 15: stock has the NAND driver up for a request of its own, for this
 * many driver starts, or for good (-1). */
static int stock_driver, driver_up;
static void accept_write(struct FM_CardioJob *job, char *data, int size)
{
    assert(data == (char *)buffer && size > 0 && size <= (int)sizeof buffer);
    job->buffer = data;
    submitted_bytes = (unsigned int)size;
    ++writes;
}
#include "stream.h"
int FM_Cardio_busy(void) {
    ++polls;
    if (pending && remaining > 0 && !--remaining) {
        if ((!fail || size_stored) && (pending->op == FM_CARDIO_STREAM_WRITE || pending->op == FM_CARDIO_WRITE_AT))
            file_bytes += pending->op == FM_CARDIO_WRITE_AT ? 1 : submitted_bytes;
        submitted_bytes = 0;
        finish_request(pending, fail ? 5 : 0);
        pending = 0;
    }
    return pending != 0;
}
int FM_Cardio_ready(void) { return 1; }
/* No other card transfer is in flight here; tests/host/lease.c covers it. */
int FM_Cardio_transferPending(void) { return 0; }
void FM_Cardio_abandon(struct FM_CardioJob *job) { assert(job == pending); pending = 0; job->state = FM_CARDIO_FAILED; ++abandoned; }
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern, struct FM_CardioEntry *entries, int capacity) {
    (void)folder; (void)pattern; assert(capacity == 999); job->op = FM_CARDIO_LIST; job->count = 0;
    if (file_bytes) {
        strcpy(entries[0].name, "X70_001.IMG");
        entries[0].bytes = file_bytes;
        job->count = 1;
    }
    defer(job); return 0;
}
void *x70_malloc(unsigned int size) {
    return refuse_crc_scratch && size == sizeof(struct FM_Crc32Table) + CRC_CACHE_LINE - 1 ? 0 : malloc(size);
}
void x70_free(void *data) { free(data); }
int (FM_Caches_transfer)(const void *data, unsigned int size, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags) {
    (void)flags;
    if (kind == FM_CACHES_CLEAN) {
        assert((uintptr_t)data % CRC_CACHE_LINE == 0 && size == sizeof(struct FM_Crc32Table));
        ++crc_cleans;
    } else {
        assert(kind == FM_CACHES_INVALIDATE);
        assert(data == crc_table() && size == sizeof(struct FM_Crc32Table) && crc_cleans > 0);
        ++crc_invalidations;
    }
    return 1;
}
int x70_lifetime_stopping(void) { return canceled; }
int x70_lifetime_hold(int (*stop)(void *), void *context) { (void)stop; (void)context; return 1; }
void x70_lifetime_release(int handle) { assert(handle == 1); ++released; }
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*fn)(void)) { assert(!id && ms == 10 && fn == FM_NandBackup_step); timer->running = 1; return 0; }
/* blocks.c's rule: the caller owns the driver it started, and gets BUSY while
 * stock has it up. Nothing reads NAND without owning it. */
int FM_NandBlocks_driverUp(void) {
    assert(!driver_up);
    if (stock_driver) {
        if (stock_driver > 0) --stock_driver;
        return FM_NAND_BUSY;
    }
    driver_up = 1;
    return 1;
}
void FM_NandBlocks_driverDown(void) { assert(driver_up); driver_up = 0; }
uint64_t FM_NandBlocks_flashSize(void) { assert(driver_up); return 2ULL * FM_NAND_BLOCK_BYTES; }
/* lib/nand-backup's owner rules (blocks.c; tests/host/blocks.c checks them there). */
unsigned char *FM_NandBlocks_data(int job) { return holder == job ? buffer : 0; }
int FM_NandBlocks_acquire(int job) { if (holder) return FM_NAND_BUSY; holder = job; return 1; }
void FM_NandBlocks_release(int job) { if (holder == job) holder = 0; }
int FM_NandBlocks_claim(int job) { if (holder) return FM_NAND_BUSY; holder = job; return 1; }
int FM_NandBlocks_quarantine(int job) { if (holder != job) return 0; holder = FM_NAND_JOB_QUARANTINE; return 1; }
int FM_NandBlocks_quarantined(void) { return holder == FM_NAND_JOB_QUARANTINE; }
int FM_NandBlocks_held(void) { return holder != 0; }
/* 7: another job takes the buffer between the backup's release and its install. */
static int install_finds_it_held(void) {
    if (!then_ran) {
        assert(!holder);
        holder = FM_NAND_JOB_BLOCKS;
    }
    ++then_ran;
    return FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS);
}
/* The install a backup runs as `then`: the backup has given the buffer back. */
static int install_after(void) {
    if (install_busy) {
        if (install_busy > 0) --install_busy;
        return FM_NAND_BUSY;
    }
    assert(!holder && FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == 1);
    ++then_ran;
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    return 0;
}
int FM_NandBlocks_readRange(uint64_t offset, unsigned int length, unsigned char *data,
                            int *raw_fallback) {
    unsigned int block = (unsigned int)(offset / FM_NAND_BLOCK_BYTES);
    assert(length == FM_NAND_BLOCK_BYTES && (offset % FM_NAND_BLOCK_BYTES) == 0);
    assert(driver_up && block == (unsigned int)reads && data == buffer);
    if (block)
        assert(FM_NandBackup_progress.crc32 == 0x5e1b5abbu);
    if (raw_fallback)
        *raw_fallback = (!block && raw_read) ? 1 : 0;
    memset(data, ++reads, sizeof buffer);
    return (!block && raw_read) ? raw_result : 0;
}
int main(int argc, char **argv) {
    int scenario = argc > 1 ? atoi(argv[1]) : 0;
    refuse_crc_scratch = scenario == 20;
    ranges = scenario != 25;
    raw_read = scenario == 21 || scenario == 22;
    raw_result = scenario == 22 ? -1 : 0;
    if (scenario == 15) {
        /* Stock has the driver up when the backup starts: nothing starts, and
         * the caller asks again (IN_USE; lib/fujimod-setup retries it). */
        stock_driver = 1;
        assert(FM_NandBackup_start(0) == FM_NAND_IN_USE && backup_phase == BACKUP_IDLE && !holder);
        assert(FM_NandBackup_progress.result == FM_NAND_IN_USE && released == 1);
        released = 0;
    }
    assert(FM_NandBackup_start(scenario == 4 || scenario == 23 || scenario == 24 || scenario == 8 || scenario == 9 || raw_read ? install_after :
                               scenario == 7 ? install_finds_it_held : 0) == 0);
    if (scenario == 8) install_busy = 20;
    if (scenario == 9) install_busy = -1;
    /* 13: stock has the driver up at the reads, for a while; 14: for good. */
    if (scenario == 13) stock_driver = 40;
    if (scenario == 14) stock_driver = -1;
    if (scenario == 1) fail = 1;
    if (scenario == 2) remaining = -1;
    if (scenario == 3) canceled = 1;
    /* 5: an install holds the buffer when the first read comes, and lets go;
     * 6: it never lets go. */
    if (scenario == 5 || scenario == 6) holder = FM_NAND_JOB_BLOCKS;
    if (scenario == 10 || scenario == 12) {
        while (!writes) FM_NandBackup_step();
        while (backup_job.state == FM_CARDIO_BUSY) (void)FM_Cardio_busy();
        assert(FM_Cardio_streamOpen(&backup_job) && !closes);
        canceled = 1;
    }
    for (int i = 0; i < 6200 && backup_phase != BACKUP_IDLE; ++i) {
        int before = polls;
        if (scenario == 5 && i == 50) {
            assert(!reads && !writes);
            holder = 0;
        }
        /* Another job never gets the buffer the backup holds. */
        if (holder == FM_NAND_JOB_BACKUP)
            assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_BUSY && !FM_NandBlocks_data(FM_NAND_JOB_BLOCKS));
        if (((scenario == 11 || scenario == 23) && writes == 2) || (scenario == 24 && last_bytes))
            fail = 1;
        size_stored = scenario == 23 && fail;
        FM_NandBackup_step();
        assert(polls - before <= 3); /* fixed work per timer entry */
    }
    assert(backup_phase == BACKUP_IDLE && released == 1 && !pending);
    assert(!backup_workspace);
    assert(crc_invalidations == (refuse_crc_scratch ? 0 : reads));
    /* The CRC32 covers the bytes the file holds, also when a failed read makes it end one short. */
    if (reads == 2)
        assert(FM_NandBackup_progress.crc32 == (ranges && !last_bytes ?
               x70_crc32_update(0x5e1b5abbu, buffer, sizeof buffer - 1) : 0x4bfaea64u));
    if (scenario == 20) assert(FM_NandBackup_progress.result == 0 && writes == 2 && !crc_cleans);
    /* A refused write anywhere ends the backup as failed, and nothing is installed. */
    if (scenario == 23 || scenario == 24)
        assert(FM_NandBackup_progress.result == FM_NAND_SD_CARD && !then_ran && last_bytes == (scenario == 24));
    if (scenario == 25) assert(FM_NandBackup_progress.result == FM_NAND_OK && writes == 2 && closes == 1);
    if (raw_read) {
        assert(writes == 2 && FM_NandBackup_progress.blocks_done == 2 && FM_NandBackup_progress.raw_blocks == 1);
        assert(FM_NandBackup_progress.read_failures == (unsigned int)(raw_result != 0));
        assert(FM_NandBackup_progress.result == (raw_result ? FM_NAND_READ : FM_NAND_OK));
        assert(then_ran == !raw_result);
    }
    assert(scenario == 6 || scenario == 7 ? holder == FM_NAND_JOB_BLOCKS : !holder);
    /* A finished backup never reports BUSY. */
    assert(FM_NandBackup_progress.result != FM_NAND_BUSY);
    if (scenario == 0) assert(FM_NandBackup_progress.result == 0 && reads == 2 && writes == 2 && FM_NandBackup_progress.blocks_done == 2);
    if (scenario == 1) assert(FM_NandBackup_progress.result == FM_NAND_SD_CARD && !reads);
    if (scenario == 2) assert(FM_NandBackup_progress.result == FM_NAND_SD_CARD && abandoned == 1 && !reads);
    if (scenario == 3) assert(FM_NandBackup_progress.result == FM_NAND_CANCELED && !reads);
    if (scenario == 4) assert(FM_NandBackup_progress.result == 0 && then_ran == 1 && writes == 2);
    if (scenario == 5) assert(FM_NandBackup_progress.result == 0 && reads == 2 && writes == 2);
    if (scenario == 6) assert(FM_NandBackup_progress.result == FM_NAND_IN_USE && !reads && !writes);
    /* The install is asked again while it answers BUSY, for as long as the
     * backup waits for a card write, and its last BUSY ends the backup IN_USE. */
    if (scenario == 7) assert(FM_NandBackup_progress.result == FM_NAND_IN_USE && then_ran == BACKUP_WAIT_LIMIT + 1 && writes == 2);
    if (scenario == 8) assert(FM_NandBackup_progress.result == 0 && then_ran == 1 && writes == 2 && !install_busy);
    if (scenario == 9) assert(FM_NandBackup_progress.result == FM_NAND_IN_USE && !then_ran && writes == 2);
    if (scenario == 13 || scenario == 15)
        assert(FM_NandBackup_progress.result == 0 && reads == 2 && writes == 2 && !stock_driver);
    if (scenario == 14) assert(FM_NandBackup_progress.result == FM_NAND_IN_USE && !reads && !writes);
    assert(!driver_up);
    if (scenario == 10 || scenario == 12)
        assert(FM_NandBackup_progress.result == FM_NAND_CANCELED && writes == 1 && closes == 1);
    if (scenario == 11)
        assert(FM_NandBackup_progress.result == FM_NAND_SD_CARD && writes == 2 && closes == 1 &&
               FM_NandBackup_progress.blocks_done == 1);
    /* The next listing counts the file only when every block was read and written. */
    if (scenario == 0 || scenario == 10 || scenario == 11 || (scenario >= 23 && scenario <= 25) || raw_read) {
        const int complete = scenario == 0 || scenario == 25 || scenario == 21;
        assert(file_bytes == (complete ? 2u * FM_NAND_BLOCK_BYTES :
                              raw_read || scenario >= 23 ? 2u * FM_NAND_BLOCK_BYTES - 1 : FM_NAND_BLOCK_BYTES));
        fail = size_stored = canceled = 0;
        assert(FM_NandBackup_scan() == 0);
        for (int i = 0; i < 30 && backup_phase != BACKUP_IDLE; ++i) FM_NandBackup_step();
        assert(FM_NandBackup_saved.result == FM_NAND_OK);
        assert(FM_NandBackup_saved.count == (unsigned int)complete);
        assert(!strcmp(FM_NandBackup_saved.next, "X70_002.IMG"));
    }
    if (scenario == 12) {
        reads = writes = canceled = last_bytes = 0;
        assert(FM_NandBackup_start(0) == 0);
        for (int i = 0; i < 30 && backup_phase != BACKUP_IDLE; ++i) FM_NandBackup_step();
        assert(FM_NandBackup_progress.result == FM_NAND_OK && writes == 2 && closes == 3 && last_bytes == 1 &&
               released == 2 && !holder);
    }
    return 0;
}
