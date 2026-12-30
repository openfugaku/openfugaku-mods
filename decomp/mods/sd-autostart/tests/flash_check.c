/* Host check of the SD autostart flash routine against a simulated serial NOR flash and the
 * stock driver's traced write rules (0x01074fb8, subsector path 0x01074c8c): a 4 KiB-aligned
 * 4 KiB write reads the subsector, compares all of it with the source, erases only that subsector
 * when the source sets a bit and programs the 16 pages; any other write size is refused here
 * because the installer never makes one. The driver's read reports no error. The
 * block is synthetic: a stock prefix with a literal, an erased tail and a small stub. */
#include <stdio.h>
#include <string.h>
#include "x70_checksum.h"
#include "sd_autostart.h"

#define BLOCK 0x20000u
#define SUB 0x1000u
#define REDIRECT 0x8a0u
#define STUB_AT 0x7300u
#define STOCK_WORD 0xf0007260u
#define PATCHED_WORD 0xf0007300u

int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode);
void nor_flash_read(void *destination, unsigned int flashAddress, unsigned int bytes, int mode);
volatile unsigned int nor_flash_ready = 0x77666555u;
volatile unsigned int nor_flash_sector_size = SUB;

static unsigned char flash[BLOCK];
static unsigned int erases[BLOCK / SUB], programs[BLOCK / SUB], writes, reads;
static int failWrite = -1, corruptWrite = -1, bigReads, modeFailures;
static unsigned int skipReadsFrom = 0xffffffffu;   /* reads from this one on return without copying, with no error */

void nor_flash_read(void *destination, unsigned int flashAddress, unsigned int bytes, int mode)
{
    if (mode != 0) modeFailures++;
    if (bytes > 0xff) bigReads++;
    if (reads++ >= skipReadsFrom) return;
    memcpy(destination, flash + (flashAddress - 0xf0000000u), bytes);
}

int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode)
{
    unsigned int offset = flashAddress - 0xf0000000u, index;
    int erase = 0;
    if (mode != 0 || offset % SUB || bytes != SUB || flashAddress < 0xf0000000u) return -30;
    if ((int)writes++ == failWrite) return -255;
    for (index = 0; index < bytes; index++)
        if (((const unsigned char *)source)[index] & ~flash[offset + index]) erase = 1;
    if (erase) { memset(flash + offset, 0xff, SUB); erases[offset / SUB]++; }
    programs[offset / SUB]++;
    for (index = 0; index < bytes; index++) flash[offset + index] &= ((const unsigned char *)source)[index];
    if ((int)writes - 1 == corruptWrite) flash[offset + 7] ^= 1;
    return 0;
}

static unsigned char stock[BLOCK], patched[BLOCK], uninstalled[BLOCK], stub[96];
static struct SdAutostart_Image image;

static void put(unsigned char *at, unsigned int value)
{
    for (int index = 0; index < 4; index++) at[index] = (unsigned char)(value >> 8 * index);
}

static unsigned int crc(const unsigned char *block) { return x70_crc32(block, BLOCK); }

static void setup(void)
{
    unsigned int index;
    memset(stock, 0xff, sizeof stock);
    for (index = 0; index < STUB_AT; index++) stock[index] = (unsigned char)(index * 7 + 3);
    put(stock + REDIRECT, STOCK_WORD);
    for (index = 0; index < sizeof stub; index++) stub[index] = (unsigned char)(0x20 + index);
    memcpy(patched, stock, BLOCK);
    put(patched + REDIRECT, PATCHED_WORD);
    memcpy(patched + STUB_AT, stub, sizeof stub);
    memcpy(uninstalled, patched, BLOCK);
    put(uninstalled + REDIRECT, STOCK_WORD);
    image = (struct SdAutostart_Image){BLOCK, crc(stock), crc(patched), crc(uninstalled), REDIRECT,
                                       STOCK_WORD, PATCHED_WORD, STUB_AT, sizeof stub, SUB,
                                       x70_crc32(stock, SUB), x70_crc32(patched, SUB),
                                       x70_crc32(stock + 7 * SUB, SUB), x70_crc32(patched + 7 * SUB, SUB),
                                       stub, 0, 0, 0, 0, 0};
}

static void load(const unsigned char *block)
{
    memcpy(flash, block, BLOCK);
    memset(erases, 0, sizeof erases);
    memset(programs, 0, sizeof programs);
    writes = reads = 0;
    failWrite = corruptWrite = -1;
    skipReadsFrom = 0xffffffffu;
}

static int failures;
#define CHECK(condition) do { if (!(condition)) { printf("line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

static int apply(int install, int *before, int *after) { return SdAutostart_apply(&image, install, before, after); }

/* The two passes sd_autostart.c runs over FUJIMOD/BLOCK0.BIN, with `file` as the file: *mask gets the
 * subsectors the scan found different; the order of the writes is kept in writeOrder. */
static unsigned int writeOrder[BLOCK / SUB];

static int restore(const unsigned char *file, unsigned int *mask)
{
    unsigned int crcs[BLOCK / SUB], crc = 0, index, written = 0;
    int differs, status;
    *mask = 0;
    for (index = 0; index < BLOCK / SUB; index++) {
        memcpy(SdAutostart_buffer, file + index * SUB, SUB);
        crcs[index] = SdAutostart_restoreScan(&image, index, &crc, &differs);
        if (differs) *mask |= 1u << index;
    }
    if (crc != image.stockCrc) return SdAutostart_Error_RESTORE_IMAGE;
    for (index = BLOCK / SUB; index-- > 0;) {
        if (!(*mask >> index & 1)) continue;
        memcpy(SdAutostart_buffer, file + index * SUB, SUB);
        if ((status = SdAutostart_restoreWrite(&image, index, crcs[index]))) return status;
        writeOrder[written++] = index;
    }
    return 0;
}

int main(void)
{
    int before, after, index, state;
    setup();

    /* The pre-check agrees with whether apply writes, and itself only reads. */
    {
        const unsigned char *const blocks[3] = {stock, patched, uninstalled};
        static const int needs[2][3] = {{0, 1, 0} /* remove: stock, patched, uninstalled */,
                                        {1, 0, 1} /* install */};
        for (index = 0; index < 3; index++) {
            int want;
            for (want = 0; want < 2; want++) {
                load(blocks[index]);
                CHECK(SdAutostart_needsWrite(&image, want, &state) == needs[want][index]);
                CHECK(writes == 0 && state == (index == 0 ? SdAutostart_State_STOCK : index == 1 ? SdAutostart_State_PATCHED : SdAutostart_State_UNINSTALLED));
                apply(want, &before, &after);
                CHECK((writes != 0) == needs[want][index]);
            }
        }
        load(stock);
        flash[0x100] ^= 0x40;
        CHECK(SdAutostart_needsWrite(&image, 1, &state) == 0 && state == SdAutostart_State_UNRECOGNIZED && SdAutostart_needsWrite(&image, 0, &state) == 0);
        load(stock);
        nor_flash_ready = 0;
        CHECK(SdAutostart_needsWrite(&image, 1, &state) == 0 && state == SdAutostart_State_UNKNOWN && reads == 0);
        nor_flash_ready = 0x77666555u;
    }

    /* The literal alone settles a request that needs no write: one 128-byte read, no block scan. */
    {
        const unsigned char *const blocks[3] = {stock, patched, uninstalled};
        static const int settles[2][3] = {{1, 0, 1} /* remove: stock, patched, uninstalled */,
                                          {0, 1, 0} /* install */};
        for (index = 0; index < 3; index++) {
            int want;
            for (want = 0; want < 2; want++) {
                load(blocks[index]);
                CHECK(SdAutostart_settled(&image, want, &state) == settles[want][index]);
                CHECK(reads == 1 && writes == 0);
                CHECK(!settles[want][index] || state == (want ? SdAutostart_State_PATCHED : SdAutostart_State_STOCK));
            }
        }
        load(patched);
        skipReadsFrom = 0;
        CHECK(SdAutostart_settled(&image, 1, &state) == 0 && state == SdAutostart_State_UNKNOWN);
        load(patched);
        nor_flash_ready = 0;
        CHECK(SdAutostart_settled(&image, 1, &state) == 0 && state == SdAutostart_State_UNKNOWN && reads == 0);
        nor_flash_ready = 0x77666555u;
    }

    load(stock);
    CHECK(apply(1, &before, &after) == 0);
    CHECK(before == SdAutostart_State_STOCK && after == SdAutostart_State_PATCHED);
    CHECK(memcmp(flash, patched, BLOCK) == 0);
    CHECK(erases[0] == 1 && erases[STUB_AT / SUB] == 0 && programs[STUB_AT / SUB] == 1 && writes == 2);
    for (index = 1; index < (int)(BLOCK / SUB); index++) CHECK(erases[index] == 0 && (index == 7 || programs[index] == 0));
    CHECK(bigReads == 0 && modeFailures == 0);

    load(patched);
    CHECK(apply(1, &before, &after) == 0 && before == SdAutostart_State_PATCHED && writes == 0);

    load(patched);
    CHECK(apply(0, &before, &after) == 0);
    CHECK(before == SdAutostart_State_PATCHED && after == SdAutostart_State_UNINSTALLED);
    CHECK(memcmp(flash, uninstalled, BLOCK) == 0);
    CHECK(writes == 1 && erases[0] == 1 && programs[7] == 0);

    load(uninstalled);
    CHECK(apply(0, &before, &after) == 0 && before == SdAutostart_State_UNINSTALLED && writes == 0);
    load(stock);
    CHECK(apply(0, &before, &after) == 0 && before == SdAutostart_State_STOCK && writes == 0);

    load(uninstalled);
    CHECK(apply(1, &before, &after) == 0 && after == SdAutostart_State_PATCHED);
    CHECK(memcmp(flash, patched, BLOCK) == 0 && writes == 1 && programs[7] == 0);

    /* Any other content is refused without a write. */
    load(stock);
    flash[0x100] ^= 0x40;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_UNRECOGNIZED_BLOCK);
    CHECK(before == SdAutostart_State_UNRECOGNIZED && writes == 0);
    load(patched);
    flash[0x7310] ^= 0x01;
    CHECK(apply(0, &before, &after) == SdAutostart_Error_UNRECOGNIZED_BLOCK && writes == 0);
    load(stock);
    flash[STUB_AT + 5] = 0x00;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_UNRECOGNIZED_BLOCK && writes == 0);

    /* Driver failures. */
    load(stock);
    failWrite = 0;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_STUB_WRITE && after == SdAutostart_State_STOCK);
    CHECK(erases[0] == 0 && erases[7] == 0);
    load(stock);
    failWrite = 1;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_LITERAL_WRITE);
    load(stock);
    corruptWrite = 0;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_STUB_VERIFY && erases[0] == 0);
    load(stock);
    corruptWrite = 1;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_LITERAL_VERIFY);
    load(stock);
    nor_flash_ready = 0;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_DRIVER_NOT_READY && writes == 0 && reads == 0);
    nor_flash_ready = 0x77666555u;
    nor_flash_sector_size = 0x10000;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_ERASE_UNIT && writes == 0);
    nor_flash_sector_size = SUB;

    /* A read the driver silently skips never reaches a write: every skip point refuses. */
    for (index = 0; index < 3; index++) {
        static const unsigned int points[3] = {0, 1024, 1024 + 31};
        load(stock);
        skipReadsFrom = points[index];
        CHECK(apply(1, &before, &after) != 0 && writes == 0);
    }
    load(patched);
    skipReadsFrom = 1024;
    CHECK(apply(0, &before, &after) != 0 && writes == 0);
    load(uninstalled);
    skipReadsFrom = 1024;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_SUBSECTOR_MISMATCH && writes == 0);

    /* A stub that would need an erase is refused before any write. */
    load(stock);
    image.stubBytes = SUB;
    CHECK(apply(1, &before, &after) == SdAutostart_Error_WOULD_ERASE_STUB && writes == 0);

    /* Restore: the rescue SD card's file is the stock block; every differing subsector is written,
     * from the top, and nothing at all when the file is not the stock block. */
    image.stubBytes = sizeof stub;
    {
        unsigned char damaged[BLOCK];
        unsigned int mask;
        memcpy(damaged, patched, BLOCK);
        memset(damaged, 0xff, SUB);                   /* power lost after the subsector-0 erase */
        load(damaged);
        CHECK(SdAutostart_check(&image, &state) == 0 && state == SdAutostart_State_UNRECOGNIZED);
        CHECK(restore(stock, &mask) == 0 && mask == (1u | 1u << 7));
        CHECK(memcmp(flash, stock, BLOCK) == 0 && writes == 2 && erases[7] == 1);
        CHECK(writeOrder[0] == 7 && writeOrder[1] == 0);
        CHECK(SdAutostart_check(&image, &state) == 0 && state == SdAutostart_State_STOCK);

        load(stock);
        CHECK(restore(stock, &mask) == 0 && mask == 0 && writes == 0);

        load(stock);
        flash[3 * SUB + 9] ^= 0x10;
        CHECK(restore(stock, &mask) == 0 && mask == 1u << 3 && writes == 1 && memcmp(flash, stock, BLOCK) == 0);

        load(patched);
        CHECK(restore(stock, &mask) == 0 && mask == (1u << 7 | 1u) && memcmp(flash, stock, BLOCK) == 0);

        /* A file that is not the stock block: nothing is written. */
        memcpy(damaged, stock, BLOCK);
        damaged[0x5000] ^= 1;
        load(patched);
        CHECK(restore(damaged, &mask) == SdAutostart_Error_RESTORE_IMAGE && writes == 0);

        /* The buffer changed after the scan: refused before the write. */
        load(patched);
        memcpy(SdAutostart_buffer, stock, SUB);
        {
            int differs;
            unsigned int crc = 0, expected = SdAutostart_restoreScan(&image, 0, &crc, &differs);
            SdAutostart_buffer[17] ^= 4;
            CHECK(SdAutostart_restoreWrite(&image, 0, expected) == SdAutostart_Error_RESTORE_IMAGE && writes == 0);
            CHECK(SdAutostart_restoreWrite(&image, BLOCK / SUB, expected) == SdAutostart_Error_RESTORE_IMAGE);
        }

        /* Driver failures. */
        load(patched);
        failWrite = 0;
        CHECK(restore(stock, &mask) == SdAutostart_Error_RESTORE_WRITE);
        load(patched);
        corruptWrite = 0;
        CHECK(restore(stock, &mask) == SdAutostart_Error_RESTORE_VERIFY);
        load(patched);
        nor_flash_ready = 0;
        CHECK(restore(stock, &mask) == SdAutostart_Error_DRIVER_NOT_READY && writes == 0);
        nor_flash_ready = 0x77666555u;
    }

    if (failures) return 1;
    printf("sd-autostart flash: all checks passed\n");
    return 0;
}
