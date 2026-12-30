#ifndef FM_INTERNAL_BACKUP_H
#define FM_INTERNAL_BACKUP_H

enum { FM_BACKUP_BLOCK_BYTES = 128 * 1024, FM_BACKUP_ALIGNMENT = 64, FM_BACKUP_BANK_BYTES = 16 * 1024 * 1024, FM_BACKUP_BANKS = 4 };

enum FM_InternalBackupState { FM_BACKUP_IDLE, FM_BACKUP_LISTING,
    FM_BACKUP_READING, FM_BACKUP_WRITING, FM_BACKUP_DONE, FM_BACKUP_FAILED, FM_BACKUP_STAGED,
    FM_BACKUP_RECEIPT_STAGED, FM_BACKUP_RECEIPT_WRITING
};
enum {
    FM_BACKUP_MEMORY = -12, FM_BACKUP_BUSY = -16, FM_BACKUP_NAMES_FULL = -28,
    FM_BACKUP_CANCELED = -125, FM_BACKUP_POISONED = -5, FM_BACKUP_WRAP = -74
};
struct FM_InternalBackupStatus {
    unsigned int state, blocks, crc32;
    int error;
    unsigned int poisoned;
    char name[13];
    /* Acknowledged blocks can run ahead of file size between checkpoints. */
    unsigned int committed_bytes;
    unsigned int block0_crc32;
    unsigned int bank_crc32[FM_BACKUP_BANKS];
    unsigned int wrap_detected;
};
extern struct FM_InternalBackupStatus FM_InternalBackup_status;
/* Native UI task only. No persisted setting or internal-storage write. */
int FM_InternalBackup_start(void);
/* Same job, with one native UI-task callback after a successfully started
 * job ends. Success means the final sized close committed every block. */
int FM_InternalBackup_start_notify(void (*complete)(int result));
void FM_InternalBackup_cancel(void);
void FM_InternalBackup_redraw(void);
/* The one job's staging block: FM_BACKUP_BLOCK_BYTES at an FM_BACKUP_ALIGNMENT boundary, contents undefined, or 0
 * when the body has none to give. No other data shares its cache lines. The mod's manifest selects the body's source:
 * block_heap.c (the native heap) or block_lease.c (a cached spare-memory lease). */
void *FM_InternalBackup_blockTake(void);
void FM_InternalBackup_blockGive(void);
#endif

