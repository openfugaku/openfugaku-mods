#ifndef NAND_BOOTLOADER_INSTALL_H
#define NAND_BOOTLOADER_INSTALL_H

#include "fm_nand_backup.h"

/* The stage-1 blocks the boot ROM loads after its header blocks, each
 * FM_NAND_BLOCK_BYTES. Results are lib/nand-backup's FM_NAND_ codes. */
enum {
    FM_NAND_BOOTLOADER_FIRST_GOOD_BLOCK = 2,
    FM_NAND_BOOTLOADER_BLOCK_COUNT = 2
};

/* Bytes the bootloader changes in one stage-1 block, with both versions. */
struct FM_NandBootloaderRun {
    unsigned int offset;
    unsigned int bytes;
    const unsigned char *stock;
    const unsigned char *patched;
};

/* One stage-1 block: CRC32 of its stock and patched contents and the runs
 * that turn one into the other. An unchanged block has no runs. */
struct FM_NandBootloaderBlock {
    unsigned int ordinal;
    unsigned int bytes;
    unsigned int stockCrc32;
    unsigned int patchedCrc32;
    unsigned int runCount;
    const struct FM_NandBootloaderRun *runs;
};

extern const struct FM_NandBootloaderBlock FM_NandBootloader_blocks[];
extern const unsigned int FM_NandBootloader_blockCount;

/* Write the bootloader into stage 1; a block already holding it is left
 * alone. BUSY, with nothing touched, while another job holds the block buffer
 * or stock has the NAND driver up. A block that fails to erase, program or
 * compare is tried again from the same checked bytes, a few times, and only
 * that block is ever written. UNWRITTEN when none of the attempts took: the
 * block may hold neither version, and the job keeps the block buffer with
 * the checked bytes until a retry writes them or the caller gives up. */
int FM_NandBootloader_install(void);

/* Restore stock stage 1, under the same rules. */
int FM_NandBootloader_uninstall(void);

/* 1 while an install or uninstall that ended UNWRITTEN keeps its bytes. Every
 * other job (state read, install, uninstall, backup) answers BUSY meanwhile. */
int FM_NandBootloader_unwritten(void);
/* Another round of attempts at the unwritten block, from the kept bytes, then
 * the rest of the job: its result. UNWRITTEN when again none took, and BUSY
 * while stock has the NAND driver up or another retry runs, both with the
 * bytes still kept; ARGUMENT when nothing is kept. Any other result ends the
 * keeping. */
int FM_NandBootloader_retry(void);
/* Lets the kept bytes go: the block stays as the last attempt left it. 1 when
 * it did; 0 when nothing is kept, or while a retry is writing them (they
 * stay kept, and whatever is held for them must stay held). */
int FM_NandBootloader_giveUp(void);

/* 1 when both stage-1 blocks hold the patched bootloader, 0 when both hold
 * stock, and negative when a block holds neither version or they disagree.
 * BUSY while a backup or install holds the NAND block buffer, or stock has
 * the NAND driver up. */
int FM_NandBootloader_installed(void);

/* Backs up the internal flash (lib/nand-backup), then installs the
 * bootloader only when every block was read and written. */
int FM_NandBootloader_backupAndInstall(void);

/* FM_NandBootloader_usb commands (the USB query tag). */
enum {
    FM_NAND_BOOTLOADER_USB_PROGRESS = 1,
    FM_NAND_BOOTLOADER_USB_BACKUP = 2,
    FM_NAND_BOOTLOADER_USB_BACKUP_AND_INSTALL = 3,
    FM_NAND_BOOTLOADER_USB_INSTALL = 4,
    FM_NAND_BOOTLOADER_USB_UNINSTALL = 5
};
/* Runs one command for the USB debug link's query callback; always returns
 * 0, writing the command's status and FM_NandBackup_progress's address. */
int FM_NandBootloader_usb(unsigned int command, unsigned int *status, unsigned int *progress);

#endif
