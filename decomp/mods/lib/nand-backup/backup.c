/* Physical NAND main-area backup to the SD card. The timer advances it one
 * block per step; cardio callbacks only finish their jobs and never read
 * NAND. */
#include <string.h>
#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "fm_caches.h"
#include "x70_lifetime.h"
#include "api.h"
#include "fm_nand_backup.h"

/* The camera's model, from the build identity (fujimod or lib/build-info). */
extern const char fujimod_body[];

X70_SHARED static struct FM_CardioJob backup_job;
static FM_CardioMedium backup_medium;       /* the SD card the backup began on */
/* All 999 possible names fit, so a truncated listing cannot select an
 * occupied name. The pattern admits only these numbered backup names. One
 * stock heap block (20 KiB) for the listing, freed once a name is chosen; an
 * abandoned listing's request keeps it until the next backup. During copying
 * this slot owns the much smaller, optional CRC scratch allocation instead. */
X70_SHARED static void *backup_workspace;

static void release_workspace(void)
{
    x70_free(backup_workspace);
    backup_workspace = 0;
}

/* Give cache maintenance exclusive ownership of every line of the table, at
 * the largest data-cache line a provider reports (32 on EXR II, 64 on the
 * Cortex-A7 and ARMv8 bodies). */
enum { CRC_CACHE_LINE = 64 };
_Static_assert(sizeof(struct FM_Crc32Table) % CRC_CACHE_LINE == 0, "CRC scratch spans whole cache lines");

static struct FM_Crc32Table *crc_table(void)
{
    uintptr_t address = (uintptr_t)backup_workspace;
    return (void *)((address + CRC_CACHE_LINE - 1) & ~(uintptr_t)(CRC_CACHE_LINE - 1));
}

static void prepare_crc(void)
{
    backup_workspace = x70_malloc(sizeof(struct FM_Crc32Table) + CRC_CACHE_LINE - 1);
    if (backup_workspace) {
        struct FM_Crc32Table *table = crc_table();
        FM_Crc32_prepare(table);
        FM_Caches_transfer(table, sizeof *table, FM_CACHES_CLEAN, FM_CACHES_NONE);
    }
}

static unsigned int backup_crc(unsigned int previous, const void *data, unsigned int bytes)
{
    const struct FM_Crc32Table *table;
    if (!backup_workspace)
        return x70_crc32_update(previous, data, bytes);
    table = crc_table();
    /* This step can run on a different core from prepare_crc. */
    FM_Caches_transfer(table, sizeof *table, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    return FM_Crc32_updatePrepared(table, previous, data, bytes);
}
X70_SHARED struct FM_NandBackupProgress FM_NandBackup_progress;
X70_SHARED struct FM_NandBackupSaved FM_NandBackup_saved;
/* Uncached like the progress (X70_SHARED): a start, a step and a stop may run
 * on different cores, whose caches are not coherent (lib/caches). The gate
 * orders them; what it guards must also be what every core reads. */
X70_SHARED static struct x70_timer backup_timer;
X70_SHARED static unsigned int backup_gate;
X70_SHARED static int backup_phase;
X70_SHARED static int backup_hold;
X70_SHARED static int (*backup_then)(void);
X70_SHARED static unsigned int backup_waited;
X70_SHARED static unsigned int buffer_waited;  /* steps a read has waited for another job's buffer or for stock's NAND request */
X70_SHARED static int backup_scanning;         /* the job is a scan; its result is FM_NandBackup_saved's */
X70_SHARED static unsigned int image_blocks;   /* the NAND's blocks, read when a job begins */
/* SCAN lists /BACKUP for FM_NandBackup_saved and copies nothing. */
/* A listing knows a complete backup only by its size, and the close may store
 * the size while the SD card refuses the FAT. So the image is first closed one
 * byte short; LAST_BYTE adds that byte once everything before it is stored,
 * and COMPLETE has seen that write close too. */
enum { BACKUP_IDLE, BACKUP_LIST, BACKUP_READ, BACKUP_WRITE, BACKUP_LAST_BYTE, BACKUP_COMPLETE, BACKUP_SCAN, BACKUP_INSTALL, BACKUP_CLOSE };
/* Install wait steps and the result saved while closing are mutually exclusive. */
X70_SHARED static union {
    unsigned int install_waited;
    int close_result;
} backup_end;
/* Steps (10 ms each) a cardio job may stay in flight before the backup gives
 * up on a callback that never came: 60 seconds. */
enum { BACKUP_WAIT_LIMIT = 6000 };

/* Ends the backup, or the scan, with `status` as its result. */
static void backup_finish(int status)
{
    /* Every reader of a result (lib/fujimod-setup) waits while it is BUSY, so
     * a backup that ends because the block buffer stayed held, or whose
     * install found it held, ends with IN_USE. */
    if (status == FM_NAND_BUSY)
        status = FM_NAND_IN_USE;
    /* A card write of the buffer that never called back (abandoned, or failed
     * by the cardio watchdog) may still be read by stock, which alone ends that
     * (FM_Cardio_abandon, FM_Cardio_transferPending). Until it does no job gets
     * the buffer: the step frees the quarantined buffer once stock lets go. */
    if (!FM_Cardio_transferPending() || !FM_NandBlocks_quarantine(FM_NAND_JOB_BACKUP))
        FM_NandBlocks_release(FM_NAND_JOB_BACKUP);
    if (backup_workspace && (backup_phase == BACKUP_READ || backup_phase == BACKUP_WRITE ||
            backup_job.op != FM_CARDIO_LIST ||
            (backup_job.state != FM_CARDIO_BUSY && !FM_Cardio_busy())))
        release_workspace();
    backup_phase = BACKUP_IDLE;
    if (backup_scanning)
        FM_NandBackup_saved.result = status;
    else
        FM_NandBackup_progress.result = status;
    x70_lifetime_release(backup_hold);
    backup_hold = 0;
}

/* Teardown and the timer both drive a requested close under backup_gate. */
static void backup_close(void)
{
    if (FM_Cardio_streamOpen(&backup_job))
        (void)FM_Cardio_streamClose(&backup_job);
    else
        backup_finish(backup_end.close_result);
}

static void backup_unwind(int status)
{
    if (FM_Cardio_streamOpen(&backup_job)) {
        backup_phase = BACKUP_CLOSE;
        backup_end.close_result = status;
        backup_close();
    } else {
        backup_finish(status);
    }
}

/* X-E5, X-M5 and X-S20 write a file only from its start, and stock reports
 * every write the SD card refuses there. */
static int adds_last_byte(void) { return FM_Cardio_supports(FM_CARDIO_RANGE_WRITES); }

/* TEARDOWN's stop. A start or a step that owns the gate may be reserving the
 * buffer or reading into it, and a card job in flight may still call back:
 * both answer BUSY, and TEARDOWN asks again (x70_lifetime.h). */
static int backup_stop(void *context)
{
    int status = 0;
    (void)context;
    if (!__sync_bool_compare_and_swap(&backup_gate, 0, 1))
        return X70_LIFETIME_BUSY;
    if (backup_job.state != FM_CARDIO_BUSY) {
        if (backup_phase == BACKUP_CLOSE)
            backup_close();
        else if (backup_phase != BACKUP_IDLE)
            backup_unwind(FM_NAND_CANCELED);
    }
    if (backup_phase != BACKUP_IDLE)
        status = X70_LIFETIME_BUSY;
    __sync_lock_release(&backup_gate);
    return status;
}

static int listed(const char *name)
{
    const struct FM_CardioEntry *entries = backup_workspace;
    int index;
    for (index = 0; index < backup_job.count; ++index)
        if (strcmp(name, entries[index].name) == 0)
            return index;
    return -1;
}

/* The backup name's stem before its three digits, from this build's body:
 * its letters and digits, at most five, then '_' while the 8.3 stem has
 * room. X70 gives X70_NNN.IMG, X100T X100TNNN.IMG. */
static char name_prefix[6];
static unsigned int name_prefix_length;

/* The listing pattern, PREFIX???.IMG; the listing may still read it. */
static char name_pattern[13];

static void make_prefix(void)
{
    const char *at;
    const char *src = fujimod_body;

    if (name_prefix_length)
        return;
    for (at = src; *at && name_prefix_length < 5; ++at) {
        char c = *at;
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            name_prefix[name_prefix_length++] = c;
    }
    if (name_prefix_length < 5)
        name_prefix[name_prefix_length++] = '_';
    name_prefix[name_prefix_length] = '\0';
}

void FM_NandBackup_name(char name[13], unsigned int number)
{
    make_prefix();
    memcpy(name, name_prefix, name_prefix_length);
    name[name_prefix_length] = '0' + number / 100;
    name[name_prefix_length + 1] = '0' + number / 10 % 10;
    name[name_prefix_length + 2] = '0' + number % 10;
    memcpy(name + name_prefix_length + 3, ".IMG", 5);
}

/* The first number from 001 the listing does not hold, in `name`; NAMES_FULL
 * when all 999 are taken. */
static int free_name(char *name)
{
    unsigned int number;
    for (number = 1; number <= 999; ++number) {
        FM_NandBackup_name(name, number);
        if (listed(name) < 0)
            return FM_NAND_OK;
    }
    name[0] = '\0';
    return FM_NAND_NAMES_FULL;
}

/* The listing's complete backups, those of the whole image's size, newest
 * (highest number) first. */
static void collect_saved(void)
{
    struct FM_NandBackupSaved *saved = &FM_NandBackup_saved;
    const struct FM_CardioEntry *entries = backup_workspace;
    const unsigned int bytes = image_blocks * FM_NAND_BLOCK_BYTES;
    char name[13];
    unsigned int number;
    for (number = 999; number >= 1; --number) {
        int index;
        FM_NandBackup_name(name, number);
        index = listed(name);
        if (index < 0 || entries[index].bytes != bytes)
            continue;
        if (saved->count < FM_NAND_SAVED)
            memcpy(saved->names[saved->count], name, sizeof name);
        ++saved->count;
    }
    (void)free_name(saved->next);
}

/* Reads one physical block's main bytes, corrected by the controller's ECC
 * where it can be: an erased or never-programmed block has no valid ECC, so
 * that block is read again raw and counted. The buffer keeps whatever the
 * stock reader returned, even on a failed read. Each read starts the driver
 * and shuts it down again; BUSY, with nothing read, while stock has it up. */
static int backup_read(unsigned int block, unsigned char *data)
{
    int started = FM_NandBlocks_driverUp();
    int status, raw_fallback = 0;
    if (started < 0)
        return started;
    status = FM_NandBlocks_readRange((uint64_t)block * FM_NAND_BLOCK_BYTES,
                                     FM_NAND_BLOCK_BYTES, data, &raw_fallback);
    if (raw_fallback)
        ++FM_NandBackup_progress.raw_blocks;
    FM_NandBlocks_driverDown();
    return status != 0 ? FM_NAND_READ : FM_NAND_OK;
}

__attribute__((section(".text.x70mod_runtime")))
void FM_NandBackup_step(void)
{
    struct FM_NandBackupProgress *progress = &FM_NandBackup_progress;
    unsigned char *data;
    unsigned int bytes;
    int final, submitted;
    if (!__sync_bool_compare_and_swap(&backup_gate, 0, 1))
        return;
    /* A quarantined buffer is freed once stock has let go of every card write
     * that may read it, whether or not a backup runs now. */
    if (FM_NandBlocks_quarantined() && !FM_Cardio_transferPending())
        FM_NandBlocks_release(FM_NAND_JOB_QUARANTINE);
    /* Only under the gate: a stop changes the holder only there. */
    data = FM_NandBlocks_data(FM_NAND_JOB_BACKUP);
    if (backup_phase == BACKUP_IDLE)
        goto done;
    /* The timer task advances deferred media completions before its BUSY test. */
    if (backup_job.state == FM_CARDIO_BUSY) (void)FM_Cardio_busy();
    if (backup_job.state == FM_CARDIO_BUSY) {
        if (++backup_waited > BACKUP_WAIT_LIMIT) {
            FM_Cardio_abandon(&backup_job);
            if (backup_job.state == FM_CARDIO_FAILED)
                backup_finish(FM_NAND_SD_CARD);
        }
        goto done;
    }
    backup_waited = 0;
    if (backup_phase == BACKUP_CLOSE) {
        backup_close();
        goto done;
    }
    if (x70_lifetime_stopping()) {
        backup_unwind(FM_NAND_CANCELED);
        goto done;
    }
    /* ThreadX storage returns 0x13 when /BACKUP does not exist yet; treat a
     * missing folder on the initial listing or scan as empty so the first
     * write creates it. */
    if ((backup_phase == BACKUP_LIST || backup_phase == BACKUP_SCAN) &&
        backup_job.state == FM_CARDIO_FAILED && backup_job.status == 0x13 &&
        FM_Cardio_ready()) {
        backup_job.count = 0;
    } else if (!FM_Cardio_ready() || backup_job.state == FM_CARDIO_FAILED) {
        backup_unwind(FM_NAND_SD_CARD);
        goto done;
    }
    if (backup_phase == BACKUP_SCAN) {
        collect_saved();
        backup_finish(FM_NAND_OK);
        goto done;
    }
    if (backup_phase == BACKUP_LIST) {
        if (free_name(progress->name) != FM_NAND_OK) {
            backup_finish(FM_NAND_NAMES_FULL);
            goto done;
        }
        release_workspace();
        backup_phase = BACKUP_READ;
        prepare_crc();
    } else if (backup_phase == BACKUP_WRITE) {
        ++progress->blocks_done;
        if (progress->blocks_done != progress->blocks_total) {
            backup_phase = BACKUP_READ;
        } else if (progress->read_failures) {
            backup_finish(FM_NAND_READ);
            goto done;
        } else {
            backup_phase = adds_last_byte() ? BACKUP_LAST_BYTE : BACKUP_COMPLETE;
        }
    }
    if (backup_phase == BACKUP_COMPLETE) {
        /* The final write has closed successfully before `then` runs. The
         * buffer goes back first: `then` acquires its own, so it never
         * works in a buffer another job could also be using. */
        FM_NandBlocks_release(FM_NAND_JOB_BACKUP);
        release_workspace();
        if (!backup_then) {
            backup_finish(FM_NAND_OK);
            goto done;
        }
        backup_phase = BACKUP_INSTALL;
        backup_end.install_waited = 0;
    }
    /* `then` (the install) answers BUSY, with nothing written, while stock
     * has the NAND driver up or another job holds the block buffer: ask
     * again, as long as the backup waits for a card write, then IN_USE. A
     * card taken out meanwhile ended the backup above. */
    if (backup_phase == BACKUP_INSTALL) {
        int result = backup_then();
        if (result == FM_NAND_BUSY && ++backup_end.install_waited <= BACKUP_WAIT_LIMIT)
            goto done;
        backup_finish(result);
        goto done;
    }
    /* Another cardio producer may own the service between our blocks. Do
     * not reread or reuse the buffer while waiting to submit its write. */
    if (FM_Cardio_busy())
        goto done;
    if (backup_phase == BACKUP_LAST_BYTE) {
        data[0] = data[FM_NAND_BLOCK_BYTES - 1];        /* the buffer's start is aligned for a transfer */
        progress->crc32 = x70_crc32_update(progress->crc32, data, 1);
        backup_phase = BACKUP_COMPLETE;
        if (FM_Cardio_writeAt(&backup_job, backup_medium, "BACKUP", progress->name, (char *)data, 1,
                              progress->blocks_total * FM_NAND_BLOCK_BYTES - 1) != 0)
            backup_unwind(FM_NAND_SD_CARD);
        goto done;
    }
    if (backup_phase == BACKUP_READ && !data) {
        int acquired = FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP);
        /* An install or a state read holds the buffer for a moment: wait
         * for it, as long as the backup waits for a card write. */
        if (acquired == FM_NAND_BUSY && ++buffer_waited <= BACKUP_WAIT_LIMIT)
            goto done;
        if (acquired < 0) {
            backup_finish(acquired);
            goto done;
        }
        buffer_waited = 0;
        data = FM_NandBlocks_data(FM_NAND_JOB_BACKUP);
    }
    if (backup_phase == BACKUP_READ) {
        int status = backup_read(progress->blocks_done, data);
        /* Stock's own NAND request is in flight: it ends in a moment. */
        if (status == FM_NAND_BUSY) {
            if (++buffer_waited > BACKUP_WAIT_LIMIT)
                backup_unwind(FM_NAND_IN_USE);
            goto done;
        }
        buffer_waited = 0;
        if (status == FM_NAND_NO_DRIVER) {
            backup_unwind(status);
            goto done;
        }
        if (status == FM_NAND_READ)
            ++progress->read_failures;
        backup_phase = BACKUP_WRITE;
    }
    final = progress->blocks_done + 1 == progress->blocks_total;
    /* One with a block that could not be read never gets its last byte. */
    bytes = FM_NAND_BLOCK_BYTES - (final && (progress->read_failures || adds_last_byte()) ? 1 : 0);
    progress->crc32 = backup_crc(progress->crc32, data, bytes);
    if (progress->blocks_done)
        submitted = FM_Cardio_streamWrite(&backup_job, (char *)data, (int)bytes, final);
    else
        submitted = FM_Cardio_streamStart(&backup_job, backup_medium, "BACKUP", progress->name,
                                          (char *)data, (int)bytes, final);
    if (submitted != 0)
        backup_unwind(FM_NAND_SD_CARD);
done:
    __sync_lock_release(&backup_gate);
}

/* Starts a backup, or with SCAN only its listing: reads the geometry and
 * lists /BACKUP. The result word is the progress's or the scan's. */
static int begin(int phase, int (*then)(void))
{
    int *result = phase == BACKUP_SCAN ? &FM_NandBackup_saved.result
                                       : &FM_NandBackup_progress.result;
    uint64_t flash_size = 0;
    int started;
    int status = FM_NAND_OK;
    if (!__sync_bool_compare_and_swap(&backup_gate, 0, 1))
        return FM_NAND_BUSY;
    if (backup_phase != BACKUP_IDLE || FM_Cardio_busy()) {
        status = FM_NAND_BUSY;
        goto done;
    }
    if (phase == BACKUP_SCAN)
        memset(&FM_NandBackup_saved, 0, sizeof FM_NandBackup_saved);
    else
        memset(&FM_NandBackup_progress, 0, sizeof FM_NandBackup_progress);
    backup_scanning = phase == BACKUP_SCAN;
    backup_job.state = FM_CARDIO_IDLE;
    backup_medium = FM_CardioCurrentMedium();
    /* A backup that timed out left its count past the limit: the next one
     * would abandon its listing at its first step. */
    backup_waited = 0;
    buffer_waited = 0;
    backup_then = then;
    backup_hold = x70_lifetime_hold(backup_stop, 0);
    if (backup_hold < 0) {
        status = FM_NAND_CANCELED;
        *result = status;
        goto done;
    }
    /* The geometry comes from the driver, so it is read with the driver up,
     * and with the NAND claimed: a stage-1 read on another task (the BOOT
     * SETUP status) holds the lease while it starts the driver, reads and
     * shuts it down, and must not find it shut down under it. */
    if (FM_NandBlocks_claim(FM_NAND_JOB_BACKUP) != 1) {
        status = FM_NAND_IN_USE;
        goto failed;
    }
    started = FM_NandBlocks_driverUp();
    if (started == 1) {
        flash_size = FM_NandBlocks_flashSize();
        FM_NandBlocks_driverDown();
    }
    FM_NandBlocks_release(FM_NAND_JOB_BACKUP);
    /* Stock has the driver up for a request of its own: the caller asks again. */
    if (started < 0) {
        status = started == FM_NAND_BUSY ? FM_NAND_IN_USE : FM_NAND_NO_DRIVER;
        goto failed;
    }
    if (!flash_size || (flash_size % FM_NAND_BLOCK_BYTES) != 0) {
        status = FM_NAND_GEOMETRY;
        goto failed;
    }
    image_blocks = (unsigned int)(flash_size / FM_NAND_BLOCK_BYTES);
    if (phase != BACKUP_SCAN)
        FM_NandBackup_progress.blocks_total = image_blocks;
    if (!backup_workspace)
        backup_workspace = x70_malloc(999 * sizeof(struct FM_CardioEntry));
    /* The block buffer is reserved by the first read step. */
    if (!backup_workspace) {
        status = FM_NAND_MEMORY;
        goto failed;
    }
    if (!backup_timer.running && x70_timer_start(&backup_timer,
            X70_TIMER_PERIODIC, 10, FM_NandBackup_step) != 0) {
        status = FM_NAND_TIMER;
        goto failed;
    }
    backup_phase = phase;
    *result = FM_NAND_BUSY;
    make_prefix();
    memcpy(name_pattern, name_prefix, name_prefix_length);
    memcpy(name_pattern + name_prefix_length, "???.IMG", 8);
    if (FM_Cardio_list(&backup_job, "BACKUP", name_pattern, backup_workspace, 999) != 0) {
        status = FM_NAND_SD_CARD;
        goto failed;
    }
    goto done;
failed:
    backup_finish(status);
done:
    __sync_lock_release(&backup_gate);
    return status;
}

__attribute__((section(".text.x70mod_runtime")))
int FM_NandBackup_start(int (*then)(void))
{
    return begin(BACKUP_LIST, then);
}

int FM_NandBackup_scan(void)
{
    return begin(BACKUP_SCAN, 0);
}
