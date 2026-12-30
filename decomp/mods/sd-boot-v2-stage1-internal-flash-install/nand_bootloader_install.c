/* Install or remove the EXR II NAND bootloader by rewriting only the two
 * stage-1 NAND blocks. Each block is erased, programmed with the erased
 * software spare vector and compared, one block at a time, with the stock
 * routines the stock physical block writer is built from. */
#include <string.h>
#include "x70mod.h"
#include "x70_checksum.h"
#include "api.h"
#include "fm_nand_backup.h"
#include "fm_nand_bootloader.h"

/* Erases, programs and compares one physical block, and never another. The
 * stock physical block writer (nand_write_physical_blocks) is not used: when
 * a program or its compare fails it goes on to the next physical block and
 * programs the same bytes there, and its bad-block limit of 0 means no
 * limit, so a failed stage-1 block would cost the block behind it too. These
 * are that writer's own steps for one block, under its driver lock. The
 * compare reads each page into stock's page buffer, so `data` still holds
 * the bytes it held before the call, whatever the result. */
static int write_block(unsigned int block, unsigned char *data,
                       unsigned int pages_per_block)
{
    static const unsigned int erased_spare[4] = {
        0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu
    };
    unsigned int page = block * pages_per_block;
    int status;

    nand_lock_driver();
    /* Always program from an erased state: the installed medium can have
     * programmed main bytes with erased-looking spare (the controller
     * maintains ECC). */
    status = nand_erase_repeated(page, 1, 0);
    if (status == 0) {
        nand_write_vector_words(erased_spare);
        status = nand_write_block_pages(block, data, 0, 1, 0);
    }
    if (status == 0)
        status = nand_verify_physical_pages(page, data, pages_per_block, 0, 1, 0);
    nand_unlock_driver();
    return status == 0 ? FM_NAND_OK : FM_NAND_WRITE;
}

/* The block against `data` again, page by page, without reading into the
 * block buffer: that buffer is the only copy of the bytes until the block is
 * known to hold them. */
static int compare_block(unsigned int block, unsigned char *data, unsigned int pages_per_block)
{
    int status;
    nand_lock_driver();
    status = nand_verify_physical_pages(block * pages_per_block, data, pages_per_block, 0, 1, 0);
    nand_unlock_driver();
    return status == 0 ? FM_NAND_OK : FM_NAND_VERIFY;
}

/* Full attempts (erase, program, compare) at one block in one round, and the
 * reads of the final compare before an attempt counts as failed. */
enum { WRITE_TRIES = 4, COMPARE_TRIES = 3 };

/* A block no attempt of a round wrote. It may hold neither version now, and
 * the block buffer, which the job keeps (FM_NAND_JOB_BLOCKS), is the only copy
 * of the bytes it must hold: FM_NandBootloader_retry runs another round from
 * them and FM_NandBootloader_giveUp lets them go. The driver is not kept up
 * between rounds: that would hold stock's NAND operation lock, and any stock
 * task that then needed internal flash, the UI task included, would wait for
 * it without a timeout. Uncached like the lease (lib/nand-backup): the
 * install after a backup runs on the timer task and the retry on the UI's. */
enum { UNWRITTEN_NONE, UNWRITTEN_KEPT, UNWRITTEN_RETRYING };
X70_SHARED static volatile int unwritten;
X70_SHARED static unsigned int unwritten_block;
X70_SHARED static unsigned char unwritten_index, unwritten_install;

/* Good-block ordinals are not physical erase-block addresses: the ROM skips
 * blocks whose spare markers classify as bad. The stage-1 payload lives in
 * the third and fourth good blocks. */
static int locate_stage1_blocks(unsigned int *blocks, unsigned int pages_per_block)
{
    unsigned int block, good = 0, found = 0;
    unsigned int count = nand_get_block_count();
    for (block = 0; block < count && found < FM_NAND_BOOTLOADER_BLOCK_COUNT; ++block) {
        unsigned int spare[4];
        int status = nand_read_four_registers(block * pages_per_block, spare, 1, 0);
        int classification;
        if (status != 0)
            return FM_NAND_READ;
        classification = nand_classify_spare_markers(spare);
        if (classification == 2)
            continue;
        if (good >= FM_NAND_BOOTLOADER_FIRST_GOOD_BLOCK) {
            blocks[good - FM_NAND_BOOTLOADER_FIRST_GOOD_BLOCK] = block;
            ++found;
        }
        ++good;
    }
    return found == FM_NAND_BOOTLOADER_BLOCK_COUNT ? FM_NAND_OK
                                                    : FM_NAND_GEOMETRY;
}

/* Puts one version's bytes of every run into the block buffer. */
static void apply_runs(const struct FM_NandBootloaderBlock *entry, int install)
{
    unsigned int index;
    for (index = 0; index < entry->runCount; ++index) {
        const struct FM_NandBootloaderRun *run = &entry->runs[index];
        memcpy(FM_NandBlocks_data(FM_NAND_JOB_BLOCKS) + run->offset, install ? run->patched : run->stock,
               run->bytes);
    }
}

/* 0 when the block buffer holds the wanted version, 1 when it holds the
 * other one, -1 when it holds neither. */
static int block_state(const struct FM_NandBootloaderBlock *entry, int install)
{
    unsigned int crc = x70_crc32(FM_NandBlocks_data(FM_NAND_JOB_BLOCKS), entry->bytes);
    if (crc == (install ? entry->patchedCrc32 : entry->stockCrc32))
        return 0;
    if (crc == (install ? entry->stockCrc32 : entry->patchedCrc32))
        return 1;
    return -1;
}

/* One round at `block` from the block buffer, which holds `entry`'s wanted
 * version: OK when an attempt was written and a second compare, read up to
 * COMPARE_TRIES times, found the block equal to bytes whose CRC32 is still
 * the wanted version's; WRITE when none did; VERIFY when the buffer no longer
 * holds the wanted bytes, with nothing more programmed from it. Nothing here
 * reads into the buffer, so after WRITE it still holds the wanted bytes. */
static int write_round(const struct FM_NandBootloaderBlock *entry, int install,
                       unsigned int block, unsigned int pages_per_block)
{
    unsigned char *data = FM_NandBlocks_data(FM_NAND_JOB_BLOCKS);
    unsigned int attempt, read;

    for (attempt = 0; attempt < WRITE_TRIES; ++attempt) {
        /* Every attempt starts from bytes whose CRC32 is the wanted
         * version's; write_block leaves them as they are. */
        if (block_state(entry, install) != 0)
            return FM_NAND_VERIFY;
        if (write_block(block, data, pages_per_block) != FM_NAND_OK)
            continue;
        for (read = 0; read < COMPARE_TRIES; ++read)
            if (compare_block(block, data, pages_per_block) == FM_NAND_OK)
                return block_state(entry, install) == 0 ? FM_NAND_OK : FM_NAND_VERIFY;
    }
    return FM_NAND_WRITE;
}

/* The job, for a caller that holds the block buffer and started the driver:
 * it gives both back, except the buffer when it ends UNWRITTEN. */
static int install_started(int install)
{
    unsigned int blocks[FM_NAND_BOOTLOADER_BLOCK_COUNT];
    unsigned char write[FM_NAND_BOOTLOADER_BLOCK_COUNT];
    unsigned int pages_per_block;
    unsigned char *block_data = FM_NandBlocks_data(FM_NAND_JOB_BLOCKS);
    int status = FM_NAND_OK;
    unsigned int index;

    pages_per_block = nand_get_pages_per_block();
    if (pages_per_block == 0
            || pages_per_block * nand_get_page_size() != FM_NAND_BLOCK_BYTES
            || FM_NandBootloader_blockCount != FM_NAND_BOOTLOADER_BLOCK_COUNT) {
        status = FM_NAND_GEOMETRY;
        goto finish;
    }

    status = locate_stage1_blocks(blocks, pages_per_block);
    if (status != FM_NAND_OK)
        goto finish;

    /* Check both blocks before changing either one. */
    for (index = 0; index < FM_NAND_BOOTLOADER_BLOCK_COUNT; ++index) {
        const struct FM_NandBootloaderBlock *entry = &FM_NandBootloader_blocks[index];
        int state;
        if (entry->ordinal != FM_NAND_BOOTLOADER_FIRST_GOOD_BLOCK + index
                || entry->bytes != FM_NAND_BLOCK_BYTES) {
            status = FM_NAND_GEOMETRY;
            goto finish;
        }
        if (FM_NandBlocks_read(blocks[index], block_data, 1) != 0) {
            status = FM_NAND_READ;
            goto finish;
        }
        state = block_state(entry, install);
        if (state < 0) {
            status = FM_NAND_REFUSED;
            goto finish;
        }
        write[index] = (unsigned char)state;
    }

    /* Each write starts from the block read again and checked again, so the
     * written bytes are the checked version with only the runs changed. */
    for (index = 0; index < FM_NAND_BOOTLOADER_BLOCK_COUNT; ++index) {
        const struct FM_NandBootloaderBlock *entry = &FM_NandBootloader_blocks[index];
        if (!write[index])
            continue;
        if (FM_NandBlocks_read(blocks[index], block_data, 1) != 0) {
            status = FM_NAND_READ;
            goto finish;
        }
        if (block_state(entry, install) != 1) {
            status = FM_NAND_REFUSED;
            goto finish;
        }
        apply_runs(entry, install);
        if (block_state(entry, install) != 0) {
            status = FM_NAND_REFUSED;
            goto finish;
        }
        /* From here the block may be erased, and the buffer is the only copy
         * of what it must hold. */
        status = write_round(entry, install, blocks[index], pages_per_block);
        if (status == FM_NAND_WRITE) {
            /* No attempt took: keep the buffer and its bytes for a retry. */
            unwritten_block = blocks[index];
            unwritten_index = (unsigned char)index;
            unwritten_install = (unsigned char)install;
            unwritten = UNWRITTEN_KEPT;
            FM_NandBlocks_driverDown();
            return FM_NAND_UNWRITTEN;
        }
        if (status != FM_NAND_OK)
            goto finish;
    }

finish:
    FM_NandBlocks_driverDown();
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    return status;
}

static int install_blocks(int install)
{
    int started;
    /* BUSY while a backup, another install or a state read holds the buffer. */
    int acquired = FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS);

    if (acquired < 0)
        return acquired;
    /* Only on a driver this call started: BUSY, with nothing touched, while
     * stock has it up for a request of its own (lib/nand-backup). */
    started = FM_NandBlocks_driverUp();
    if (started != 1) {
        FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
        return started < 0 ? started : FM_NAND_BUSY;
    }
    return install_started(install);
}

int FM_NandBootloader_unwritten(void)
{
    return unwritten != UNWRITTEN_NONE;
}

__attribute__((section(".text.x70mod_runtime")))
int FM_NandBootloader_retry(void)
{
    const struct FM_NandBootloaderBlock *entry;
    unsigned int pages_per_block;
    int install, started, status;

    if (!__sync_bool_compare_and_swap(&unwritten, UNWRITTEN_KEPT, UNWRITTEN_RETRYING))
        return unwritten == UNWRITTEN_NONE ? FM_NAND_ARGUMENT : FM_NAND_BUSY;
    entry = &FM_NandBootloader_blocks[unwritten_index];
    install = unwritten_install;
    /* Stock has the driver up: nothing touched, the bytes are still kept. */
    started = FM_NandBlocks_driverUp();
    if (started != 1) {
        unwritten = UNWRITTEN_KEPT;
        return started < 0 ? started : FM_NAND_BUSY;
    }
    pages_per_block = nand_get_pages_per_block();
    if (pages_per_block == 0 || pages_per_block * nand_get_page_size() != FM_NAND_BLOCK_BYTES) {
        FM_NandBlocks_driverDown();
        unwritten = UNWRITTEN_KEPT;
        return FM_NAND_GEOMETRY;
    }
    status = write_round(entry, install, unwritten_block, pages_per_block);
    if (status == FM_NAND_WRITE) {
        FM_NandBlocks_driverDown();
        unwritten = UNWRITTEN_KEPT;
        return FM_NAND_UNWRITTEN;
    }
    if (status == FM_NAND_OK) {
        /* Written. The whole job again, on the same buffer and driver, so no
         * other job can come between: it checks both blocks and finishes
         * the rest, and may itself end UNWRITTEN. */
        unwritten = UNWRITTEN_NONE;
        return install_started(install);
    }
    /* The buffer no longer holds the bytes: nothing left to keep. */
    FM_NandBlocks_driverDown();
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    unwritten = UNWRITTEN_NONE;
    return status;
}

int FM_NandBootloader_giveUp(void)
{
    if (!__sync_bool_compare_and_swap(&unwritten, UNWRITTEN_KEPT, UNWRITTEN_NONE))
        return 0;
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    return 1;
}

__attribute__((section(".text.x70mod_runtime")))
int FM_NandBootloader_install(void)
{
    return install_blocks(1);
}

__attribute__((section(".text.x70mod_runtime")))
int FM_NandBootloader_uninstall(void)
{
    return install_blocks(0);
}

/* Reads both stage-1 blocks the way the installer does and reports which
 * version they hold. A block matching neither version is refused. Only a
 * block whose two versions differ tells the state; a pair of those that
 * disagreed would be refused too. */
__attribute__((section(".text.x70mod_runtime")))
int FM_NandBootloader_installed(void)
{
    unsigned int blocks[FM_NAND_BOOTLOADER_BLOCK_COUNT];
    unsigned int pages_per_block;
    unsigned char *block_data;
    int started;
    int status = FM_NAND_OK;
    int acquired = FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS);
    int saw_patched = 0;
    int saw_stock = 0;
    unsigned int index;

    /* BUSY while a backup or install owns the shared block buffer, or stock
     * has the driver up: the spare reads below are raw controller commands
     * and must not run beside a stock request in flight. */
    if (acquired < 0)
        return acquired;
    started = FM_NandBlocks_driverUp();
    if (started != 1) {
        FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
        return started < 0 ? started : FM_NAND_BUSY;
    }
    block_data = FM_NandBlocks_data(FM_NAND_JOB_BLOCKS);

    pages_per_block = nand_get_pages_per_block();
    if (pages_per_block == 0
            || pages_per_block * nand_get_page_size() != FM_NAND_BLOCK_BYTES
            || FM_NandBootloader_blockCount != FM_NAND_BOOTLOADER_BLOCK_COUNT) {
        status = FM_NAND_GEOMETRY;
        goto finish;
    }

    status = locate_stage1_blocks(blocks, pages_per_block);
    if (status != FM_NAND_OK)
        goto finish;

    for (index = 0; index < FM_NAND_BOOTLOADER_BLOCK_COUNT; ++index) {
        const struct FM_NandBootloaderBlock *entry = &FM_NandBootloader_blocks[index];
        int state;
        if (entry->ordinal != FM_NAND_BOOTLOADER_FIRST_GOOD_BLOCK + index
                || entry->bytes != FM_NAND_BLOCK_BYTES) {
            status = FM_NAND_GEOMETRY;
            goto finish;
        }
        if (FM_NandBlocks_read(blocks[index], block_data, 1) != 0) {
            status = FM_NAND_READ;
            goto finish;
        }
        /* block_state(entry, 1) is 0 for the patched bytes and 1 for stock. */
        state = block_state(entry, 1);
        if (state < 0) {
            status = FM_NAND_REFUSED;
            goto finish;
        }
        /* A block whose two versions are identical matches either state. */
        if (entry->stockCrc32 == entry->patchedCrc32)
            continue;
        if (state == 0)
            saw_patched = 1;
        else
            saw_stock = 1;
    }
    if (saw_patched && saw_stock)
        status = FM_NAND_REFUSED;
    else
        status = saw_patched ? 1 : 0;

finish:
    FM_NandBlocks_driverDown();
    FM_NandBlocks_release(FM_NAND_JOB_BLOCKS);
    return status;
}

__attribute__((section(".text.x70mod_runtime")))
int FM_NandBootloader_backupAndInstall(void)
{
    return FM_NandBackup_start(FM_NandBootloader_install);
}

/* The USB debug link's query callback: the stock dispatcher passes the
 * query tag in r0 and its two output words, and treats any return other than
 * 0 as a dispatcher status (1 starts a service transition), so this always
 * returns 0. The command's status goes to the first output word and the
 * progress record's address to the second. */
__attribute__((section(".text.x70mod_runtime")))
int FM_NandBootloader_usb(unsigned int command, unsigned int *status, unsigned int *progress)
{
    int result;
    switch (command) {
    case FM_NAND_BOOTLOADER_USB_PROGRESS: result = FM_NAND_OK; break;
    case FM_NAND_BOOTLOADER_USB_BACKUP: result = FM_NandBackup_start(0); break;
    case FM_NAND_BOOTLOADER_USB_BACKUP_AND_INSTALL: result = FM_NandBootloader_backupAndInstall(); break;
    case FM_NAND_BOOTLOADER_USB_INSTALL: result = FM_NandBootloader_install(); break;
    case FM_NAND_BOOTLOADER_USB_UNINSTALL: result = FM_NandBootloader_uninstall(); break;
    default: result = FM_NAND_ARGUMENT; break;
    }
    *status = (unsigned int)result;
    *progress = (unsigned int)&FM_NandBackup_progress;
    return 0;
}

/* Called over the USB debug link until a FUJIMOD SET-UP row calls it. */
X70_TOOL_ENTRY(FM_NandBootloader_usb);
