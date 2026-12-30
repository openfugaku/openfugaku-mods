/* Held-button SD card recovery: rewrite EXR II stage-1 NAND blocks with stock
 * bytes from FM_STG1.BIN. It uses the boot ROM's NAND and card routines and
 * the stock driver's erase and page-program register sequences, and never
 * reads or runs NAND code before the blocks verify. Facts come from
 * recovery_facts.generated.h, which the builder derives from the catalog. */
#include "rom_nand.h"
#include "recovery_facts.generated.h"
#include "mbedtls/sha256.h"
#include <string.h>

#define NAND(offset) FM_REG(0xfff52000u + (offset))
#define DMA_ALIAS 0x40000000u
#define PAGE_BYTES 2048u
#define BLOCK_PAGES 64u
#define STATUS FM_REG(FM_RECOVERY_STATUS)
#define RESULT FM_REG(FM_RECOVERY_RESULT)
#define TRAIL FM_REG(FM_RECOVERY_TRAIL)
#define WRITE_POLLS 100000000u

/* The builder sets this word in a probe card's ffboot.bin: the program reads
 * the NAND boot header, then boots stock without touching the card. */
const volatile unsigned int fm_recovery_probe = 0;

enum step {
    STEP_START = 1, STEP_HEADER, STEP_IDENTITY, STEP_CARD, STEP_FILE, STEP_CURRENT,
    STEP_ERASE, STEP_PROGRAM, STEP_VERIFY, STEP_STOCK,
};
enum refusal { NO_CHIP = 1, NO_HEADER, NO_BODY, NO_FILE, FILE_DIFFERS, NOT_STAGE1, NO_BLOCK, WRITE_FAILED, VERIFY_FAILED };

static void progress(unsigned int step, unsigned int detail)
{
    STATUS = 0x5ec00000u | step << 16 | detail;
    TRAIL |= 1u << step;
}

static unsigned int refuse(unsigned int step, unsigned int reason)
{
    STATUS = RESULT = 0xbad00000u | step << 16 | reason;
    return ~0u;
}

/* The ROM's card and NAND initializations write whole values to the block
 * clock-enable bitmap 0xfff88030 (0x200 card, 0x800 NAND), so mounting the
 * card stops the NAND clock until NAND is initialized again; the ROM's NAND
 * waits are unbounded. */
static int rom_load(unsigned int chip, unsigned int count, unsigned int ecc)
{
    fm_nand_initialize(chip);
    return ((int (*)(unsigned int, unsigned int, unsigned int, unsigned int))FM_ROM_NAND_LOAD)(
               chip, FM_STAGE1_BUFFER, count, ecc) == 0;
}

/* A refusal before any erase leaves NAND as it was: boot it as a buttonless
 * boot would, so the result word can be read over USB. */
static unsigned int refuse_unchanged(unsigned int step, unsigned int reason,
                                     unsigned int chip, unsigned int count, unsigned int ecc)
{
    refuse(step, reason);
    return rom_load(chip, count, ecc) ? 0 : ~0u;
}

/* The ROM's FAT volume record, 0x30 bytes, as boot_fs_mount fills it. */
struct rom_volume {
    unsigned char fat_type, sectors_per_cluster, file_open, sector_in_cluster;
    unsigned int reserved04;
    unsigned char *directory_record;
    unsigned int cluster_count, volume_start_sector, root_location, first_data_sector;
    unsigned int file_position, file_size, start_cluster, current_cluster, current_sector;
};

/* Good blocks counted as the ROM's loader counts them. */
static unsigned int good_block(unsigned int chip, unsigned int ordinal)
{
    unsigned int block;
    for (block = 0; block < 0x800; ++block)
        if (fm_nand_probe(chip, block) == 0 && ordinal-- == 0)
            return block;
    return ~0u;
}

static int wait_done(unsigned int polls)
{
    unsigned int i;
    for (i = 0; i < polls && !(NAND(0x54) & 1u); ++i) {}
    if (!(NAND(0x54) & 1u))
        return -1;
    NAND(0x54) = 0xe0001u;
    return 0;
}

/* The NAND status byte's FAIL bit, as stock reads it after a program or erase. */
static int finish(int result)
{
    if (result == 0 && (NAND(0x28) >> 24 & 1u))
        result = -1;
    NAND(0x18) = 0x80a3u;
    return result;
}

/* Stock nand_erase_repeated, polled. */
static int erase_block(unsigned int row)
{
    NAND(0x1c) = 0x60d07000u;
    NAND(0x18) = 0x8093u;
    NAND(0x20) = 0;
    NAND(0x24) = row;
    (void)NAND(0x04);
    NAND(0x04) = 0x108u;
    NAND(0x08) = 0x802046u;
    return finish(wait_done(WRITE_POLLS));
}

/* Stock nand_write_transfer for one page with transmit DMA. The spare
 * metadata words are all ones, as nand_write_physical_blocks writes them. */
static int program_page(unsigned int row, unsigned int source)
{
    unsigned int i;
    int result;
    for (i = 0; i < 4; ++i)
        NAND(0x40 + 4 * i) = 0xffffffffu;
    NAND(0x820) = (NAND(0x820) & 0xef8fcfffu) | 0x1000u | 4u << 20 | 0x80000000u;
    NAND(0x804) = 0x10000u;
    NAND(0x824) = source | DMA_ALIAS;
    NAND(0x828) = 0x100000u;
    NAND(0x80c) = 1u;
    NAND(0x844) = 0;
    NAND(0x820) &= 0xefffffffu;
    NAND(0x804) |= 1u;
    NAND(0x1c) = 0x80107004u;
    NAND(0x5c) = 0x1010u;
    NAND(0x18) = 0x8093u;
    NAND(0x20) = 0;
    NAND(0x24) = row;
    (void)NAND(0x04);
    NAND(0x04) = 0x108u;
    NAND(0x08) = 0x802362u;
    result = wait_done(WRITE_POLLS);
    NAND(0x80c) = 1u;
    NAND(0x804) = 0x10000u;
    NAND(0x804) &= ~1u;
    while (NAND(0x810) & 1u) {}
    NAND(0x820) &= 0xefffffffu;
    return finish(result);
}

/* The first 1 KiB of a block, as stage 2's identity read transfers it. */
static int read_table(unsigned int block, unsigned int *table)
{
    unsigned int i;
    NAND(0x8a0) = 0x401000u;
    NAND(0x8a4) = (unsigned int)table | DMA_ALIAS;
    NAND(0x8a8) = 1024u;
    NAND(0x884) = 0x10001u;
    NAND(0xe8) = 0x10003u;
    NAND(0x1c) = 0x300002u;
    NAND(0x04) = 0x100u;
    NAND(0x18) = 0x8003u;
    NAND(0x20) = 0;
    NAND(0x24) = block * BLOCK_PAGES;
    NAND(0x58) = 512u;
    i = (NAND(0x08) & 0xff77e000u) | 0x13b3u;
    NAND(0x08) = i;
    NAND(0x08) = i | 0x800000u;
    if (wait_done(1000000u) != 0 || (NAND(0x04) & 0x100u))
        return -1;
    return 0;
}

static const struct fm_recovery_body *identify(unsigned int chip)
{
    unsigned int table[256] __attribute__((aligned(32)));
    unsigned char digest[32];
    unsigned int i, block;
    for (i = 0; i < FM_RECOVERY_BODIES; ++i) {
        const struct fm_recovery_body *body = &fm_recovery_bodies[i];
        block = good_block(chip, body->table_offset / body->block_bytes);
        if (block == ~0u || read_table(block, table) != 0
            || mbedtls_sha256((const unsigned char *)table, sizeof table, digest, 0) != 0)
            continue;
        if (memcmp(digest, body->table_sha256, sizeof digest) == 0)
            return body;
    }
    return 0;
}

static int boot_header(unsigned int chip, unsigned int *count, unsigned int *ecc)
{
    unsigned int header[256], ordinal, block, page;
    for (ordinal = 0; ordinal < 2; ++ordinal) {
        block = good_block(chip, ordinal);
        for (page = 0; block != ~0u && page < 6; page += 2) {
            if (fm_nand_sector(chip, header, block, page) != 0
                || fm_nand_sector(chip, header + 128, block, page + 1) != 0)
                continue;
            if (header[0] == 0x00ffaa55u && header[1] == 0x01234567u && header[2] == 0x89abcdefu) {
                *count = header[6] & 0x3ffffu;
                *ecc = (header[4] >> 8) & 7u;
                return 0;
            }
        }
    }
    return -1;
}

static unsigned int read_file(unsigned int limit)
{
    struct rom_volume volume;
    unsigned int attempt, offset, chunk;
    unsigned short actual;
    /* boot_fs_mount reads the ROM command table through RAM 0x22e0, which
     * ffboot.bin occupied when the ROM loaded it. */
    memcpy((void *)FM_ROM_COMMAND_DESTINATION, (const void *)FM_ROM_COMMAND_SOURCE,
           FM_ROM_COMMAND_BYTES);
    for (attempt = 0; attempt < 3; ++attempt) {
        memset(&volume, 0, sizeof volume);
        if (((unsigned int (*)(struct rom_volume *))FM_ROM_MOUNT)(&volume) == 0)
            break;
    }
    if (attempt == 3
        || ((unsigned int (*)(const char *))FM_ROM_OPEN)(FM_RECOVERY_FILE) != 0
        || volume.file_size != limit)
        return 0;
    for (offset = 0; offset < limit; offset += chunk) {
        chunk = limit - offset < 0x8000u ? limit - offset : 0x8000u;
        actual = 0;
        if (((unsigned int (*)(void *, unsigned int, unsigned short *))FM_ROM_READ)(
                (void *)(FM_STOCK_BUFFER + offset), chunk, &actual) != 0 || actual != chunk)
            return 0;
    }
    return limit;
}

/* Erasing sets bits and programming clears them, so every state an
 * interrupted install, uninstall or recovery leaves keeps each bit that the
 * stock byte sets. The bootloader's reset literal and code space may hold
 * anything. Other content is not this body's stage 1: refuse it. */
static int stage1_state(const struct fm_recovery_body *body, const unsigned char *now,
                        const unsigned char *stock, unsigned int bytes)
{
    unsigned int at;
    for (at = 0; at < bytes; ++at) {
        if ((at >= body->literal && at < body->literal + 4)
            || (at >= body->code && at < body->code + body->code_bytes))
            continue;
        if ((now[at] & stock[at]) != stock[at])
            return -1;
    }
    return 0;
}

unsigned int fm_recovery_main(void)
{
    const struct fm_recovery_body *body;
    const unsigned char *stock = (const unsigned char *)FM_STOCK_BUFFER;
    const unsigned char *stage1 = (const unsigned char *)FM_STAGE1_BUFFER;
    unsigned int chip = fm_nand_chip(), count, ecc, i, block, page, readable, rewritten = 0;
    unsigned char digest[32];

    RESULT = 0;
    progress(STEP_START, 0);
    FM_REG(FM_ROM_POWER_HOLD) |= FM_ROM_POWER_MASK;
    /* The compiled sequences drive 2 KiB pages in 64-page blocks only. */
    if (chip != 1)
        return refuse(STEP_START, NO_CHIP);
    fm_nand_initialize(chip);

    progress(STEP_HEADER, 0);
    if (boot_header(chip, &count, &ecc) != 0)
        return refuse(STEP_HEADER, NO_HEADER);
    if (fm_recovery_probe) {
        RESULT = STATUS;
        return rom_load(chip, count, ecc) ? 0 : ~0u;
    }
    progress(STEP_IDENTITY, 0);
    body = identify(chip);
    if (body == 0 || count * body->block_bytes != body->image_bytes)
        return refuse_unchanged(STEP_IDENTITY, NO_BODY, chip, count, ecc);

    progress(STEP_CARD, 0);
    if (read_file(body->image_bytes) != body->image_bytes)
        return refuse_unchanged(STEP_CARD, NO_FILE, chip, count, ecc);
    progress(STEP_FILE, 0);
    for (i = 0; i < count; ++i)
        if (mbedtls_sha256(stock + i * body->block_bytes, body->block_bytes, digest, 0) != 0
            || memcmp(digest, body->block_sha256[i], sizeof digest) != 0)
            return refuse_unchanged(STEP_FILE, FILE_DIFFERS, chip, count, ecc);

    /* An unreadable stage 1 (an uncorrectable page) is rewritten whole. */
    progress(STEP_CURRENT, 0);
    readable = rom_load(chip, count, ecc);
    if (readable && stage1_state(body, stage1, stock, body->image_bytes) != 0)
        return refuse(STEP_CURRENT, NOT_STAGE1);

    for (i = 0; i < count; ++i) {
        unsigned int offset = i * body->block_bytes;
        if (readable && memcmp(stage1 + offset, stock + offset, body->block_bytes) == 0)
            continue;
        block = good_block(chip, 2 + i);
        if (block == ~0u)
            return refuse(STEP_ERASE, NO_BLOCK);
        rewritten |= 1u << i;
        progress(STEP_ERASE, i);
        if (erase_block(block * BLOCK_PAGES) != 0)
            return refuse(STEP_ERASE, WRITE_FAILED);
        progress(STEP_PROGRAM, i);
        for (page = 0; page < BLOCK_PAGES; ++page)
            if (program_page(block * BLOCK_PAGES + page,
                             FM_STOCK_BUFFER + offset + page * PAGE_BYTES) != 0)
                return refuse(STEP_PROGRAM, WRITE_FAILED);
    }

    /* Verify through the ROM's own stage-1 read, which leaves stage 1 where
     * the ROM's handoff expects it. */
    progress(STEP_VERIFY, 0);
    if (!rom_load(chip, count, ecc) || memcmp(stage1, stock, body->image_bytes) != 0)
        return refuse(STEP_VERIFY, VERIFY_FAILED);
    progress(STEP_STOCK, 0);
    /* Stock overwrites the status word but not this one: it tells a later
     * RAM read which blocks were rewritten. The ROM's MPU leaves RAM uncached. */
    RESULT = 0x5eca0000u | rewritten;
    return 0;
}
