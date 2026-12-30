#ifndef FM_NAND_BACKUP_H
#define FM_NAND_BACKUP_H

#include <stdint.h>

/* The internal flash (NAND or XP5 NOR) copied to the SD card, and the one block
 * buffer that flash block jobs share: this backup and the stage-1 bootloader
 * install (sd-boot-v2-stage1-internal-flash-install). README.md. */

enum { FM_NAND_BLOCK_BYTES = 0x20000 };

/* Results of NAND block jobs. */
enum {
    FM_NAND_OK = 0,
    FM_NAND_NO_DRIVER = -1,
    FM_NAND_GEOMETRY = -2,
    FM_NAND_READ = -3,
    FM_NAND_REFUSED = -4,
    FM_NAND_WRITE = -5,
    FM_NAND_VERIFY = -6,
    FM_NAND_BUSY = -7,
    FM_NAND_SD_CARD = -8,
    FM_NAND_NAMES_FULL = -9,
    FM_NAND_CANCELED = -10,
    FM_NAND_MEMORY = -11,
    FM_NAND_ARGUMENT = -12,
    FM_NAND_TIMER = -13,
    /* A finished backup whose block buffer (or its install's) another job
     * held. Never BUSY: progress readers take BUSY as still running. */
    FM_NAND_IN_USE = -14,
    /* No attempt wrote a stage-1 block, which may now hold neither version;
     * the installer keeps the checked bytes for a retry
     * (sd-boot-v2-stage1-internal-flash-install). */
    FM_NAND_UNWRITTEN = -15
};

/* The jobs that hold the block buffer. QUARANTINE is no job: it holds the
 * buffer of a job that ended while a card write of it may still be read by
 * stock. */
enum { FM_NAND_JOB_BACKUP = 1, FM_NAND_JOB_BLOCKS = 2, FM_NAND_JOB_QUARANTINE = 3 };

/* The block buffer: FM_NAND_BLOCK_BYTES, 64-byte aligned for the stock DMA
 * paths, reserved from spare memory only while a job holds it, and only one
 * job at a time. Acquire returns 1 when `job` took it, BUSY while any job
 * holds it (the same kind of job too: two installs never share it), MEMORY
 * when it cannot be reserved. Release gives it back only when `job` holds it.
 * Data is the buffer while `job` holds it, else 0. */
int FM_NandBlocks_acquire(int job);
/* Claim holds the NAND for `job` with no buffer (data stays 0), for driver
 * calls that read no block: 1, BUSY while any job holds it, or ARGUMENT.
 * Release gives it back. */
int FM_NandBlocks_claim(int job);
void FM_NandBlocks_release(int job);
unsigned char *FM_NandBlocks_data(int job);
/* Quarantine moves `job`'s buffer to QUARANTINE (1 when `job` held it): a
 * card write of it that never called back, abandoned or failed by the cardio
 * watchdog, may still be read by stock (FM_Cardio_abandon). Every acquire
 * returns BUSY and no job's data is the buffer until Release(QUARANTINE)
 * frees it, once stock has let go (FM_Cardio_transferPending 0). Quarantined is
 * 1 meanwhile. Acquire refuses QUARANTINE as a job (ARGUMENT). */
int FM_NandBlocks_quarantine(int job);
int FM_NandBlocks_quarantined(void);
/* 1 while any job, QUARANTINE included, holds the buffer. */
int FM_NandBlocks_held(void);

/* Starts the flash driver for the caller alone: 1 when this call started it,
 * NO_DRIVER when it cannot start, BUSY when it is already up. A driver that
 * is up belongs to a stock request in flight, which shuts it down when it
 * ends; the caller touches nothing and asks again. After 1 the caller owns
 * the driver (stock's requests wait) until its driverDown. */
int FM_NandBlocks_driverUp(void);
void FM_NandBlocks_driverDown(void);

/* Total internal flash size in bytes, or 0 when the geometry is unsupported. */
uint64_t FM_NandBlocks_flashSize(void);

/* Reads `length` bytes starting at `offset` into `data`. Sets `*raw_fallback`
 * to 1 when a NAND raw/no-ECC fallback read was used, else 0. Returns 0 on
 * success. */
int FM_NandBlocks_readRange(uint64_t offset, unsigned int length, unsigned char *data,
                            int *raw_fallback);

/* One physical block's main bytes through the stock physical-block request;
 * ecc 1 corrects through the controller, ecc 0 reads raw. Stock status. */
int FM_NandBlocks_read(unsigned int block, unsigned char *data, unsigned int ecc);

struct FM_NandBackupProgress {
    unsigned int blocks_done;       /* appended and closed */
    unsigned int blocks_total;
    unsigned int raw_blocks;        /* no valid ECC (erased or unprogrammed); saved raw */
    unsigned int read_failures;     /* returned bytes are saved even on error; the file then ends one byte short */
    unsigned int crc32;             /* CRC32 of every byte handed to the SD card so far */
    int result;                     /* BUSY until the backup ends, then OK or a failure */
    char name[13];                  /* relative to /BACKUP */
};
extern struct FM_NandBackupProgress FM_NandBackup_progress;

/* The complete backups in /BACKUP: files of the whole image's size. A backup
 * that was cut off, refused by the SD card or could not read every block is
 * shorter: the last byte is stored only after everything else. */
enum { FM_NAND_SAVED = 4 };
struct FM_NandBackupSaved {
    unsigned int count;                 /* complete backups listed */
    char names[FM_NAND_SAVED][13];      /* the newest of them, newest first */
    char next[13];                      /* the name the next backup takes; empty when full */
    int result;                         /* BUSY while listing, then OK or a failure */
};
extern struct FM_NandBackupSaved FM_NandBackup_saved;

/* Copies every physical block's main bytes to /BACKUP/<BODY>NNN.IMG (X70_NNN
 * on the X70, X100TNNN on the X100T; an 8.3 name from fujimod_body), NNN the
 * first free number from 001. Returns at once; a 10 ms timer advances it one
 * block at a time. `then`, when given, runs once every block is read and its
 * write closed, after the backup has given the block buffer back: it acquires
 * the buffer as its own job (FM_NAND_JOB_BLOCKS) and releases it before it
 * returns. Its result is the backup's. A backup that ends while a card write
 * of its buffer may still be read quarantines the buffer instead of freeing
 * it; its timer frees it once stock lets go. BUSY refuses a second start
 * without changing the running backup. */
int FM_NandBackup_start(int (*then)(void));
/* Backup `number`'s name (1-999), as FM_NandBackup_start names it. */
void FM_NandBackup_name(char name[13], unsigned int number);
/* Lists /BACKUP into FM_NandBackup_saved on the same timer. BUSY while a
 * backup or another scan runs. */
int FM_NandBackup_scan(void);
/* One step, as the timer runs it; a step already running ignores the call. */
void FM_NandBackup_step(void);

#endif
