/* Host check of the X-T20 two-subsector stub installer against a simulated
 * serial NOR flash and the stock driver's write rules: a 4 KiB write compares
 * the whole subsector with the source, erases it only when the source clears a
 * bit, then programs; an equal subsector is a no-op. The driver's read reports
 * no error.
 *
 * Covered orders and interruptions:
 *  - stock install: 0x2000 is written and verified before 0x1000;
 *  - v7 upgrade: same order, and the first subsector is rewritten last;
 *  - the write after the second subsector fails (power loss): v7's first
 *    subsector is untouched and the next run finishes the upgrade;
 *  - the second subsector is programmed only partly: the block is refused and
 *    v7's first subsector still holds the old stub. */
#include <stdio.h>
#include <string.h>
#include "x70_checksum.h"
#include "sd_autostart.h"

#define BLOCK 0x20000u
#define SUB 0x1000u
#define REDIRECT 0x2cu
#define STUB_AT 0x1000u
#define STUB_SECOND 0x2000u
#define STOCK_WORD 0xeb000063u
#define PATCHED_WORD 0xeb0003f3u

int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode);
int flash_read_wait(void *destination, unsigned int flashAddress, unsigned int bytes, unsigned int mode);
volatile unsigned int nor_flash_ready = 0x77666555u;
volatile unsigned int nor_flash_sector_size = SUB;
void SdAutostart_test_reset(void);   /* SD_AUTOSTART_TEST: the next power-on */

static unsigned char flash[BLOCK];
static unsigned char stub[0x1800], old_stub[0x1000];
static struct SdAutostart_Image image;
static unsigned int writes, failAt, stopAt, order[8];
static int partial;
/* Power loss while the installing code writes 0x1000: erase only, or erase
 * and program this many bytes (0 = erase only, 0xffff = full). */
static unsigned int firstHalfBytes;
static int firstHalfOnly;

static void write_word(unsigned int offset, unsigned int value)
{
    memcpy(flash + offset, &value, 4);
}

int flash_read_wait(void *destination, unsigned int flashAddress, unsigned int bytes, unsigned int mode)
{
    (void)mode;
    memcpy(destination, flash + (flashAddress - 0xf0000000u), bytes);
    return 0;
}

int nor_flash_write(unsigned int flashAddress, const void *source, unsigned int bytes, int mode)
{
    unsigned int offset = flashAddress - 0xf0000000u, index;
    (void)mode;
    if (bytes != SUB || offset % SUB) return 1;
    ++writes;
    if (failAt && writes >= failAt) return 1;
    if (stopAt && writes >= stopAt) return 0;
    order[writes - 1] = offset;
    if (!memcmp(flash + offset, source, bytes)) return 0;
    memset(flash + offset, 0xff, bytes);
    if (firstHalfOnly && offset == STUB_AT) {
        if (firstHalfBytes)
            for (index = 0; index < firstHalfBytes && index < bytes; ++index)
                flash[offset + index] = ((const unsigned char *)source)[index];
        return 0;
    }
    if (partial && offset == STUB_SECOND) {
        /* Power loss after half a page: only the first half is programmed. */
        for (index = 0; index < bytes / 4; ++index)
            flash[offset + index] = ((const unsigned char *)source)[index];
        return 0;
    }
    for (index = 0; index < bytes; ++index)
        flash[offset + index] &= ((const unsigned char *)source)[index];
    return 0;
}

static unsigned int whole(void) { return x70_crc32(flash, sizeof flash); }
static unsigned int sub(unsigned int offset) { return x70_crc32(flash + offset, SUB); }

static unsigned int stock_crc, patched_crc, uninstalled_crc, sub0_patched;
static unsigned int old_sub, old_patched, old_uninstalled;
static unsigned int sub_stock, sub_patched, second_stock, second_patched;

static void prepare_image(void)
{
    for (unsigned int i = 0; i < sizeof stub; ++i) stub[i] = (unsigned char)(0x30u + i * 7u);
    for (unsigned int i = 0; i < sizeof old_stub; ++i) old_stub[i] = (unsigned char)(0xa0u + i * 3u);

    memset(flash, 0xff, sizeof flash);
    write_word(REDIRECT, STOCK_WORD);
    stock_crc = whole();
    sub_stock = sub(STUB_AT);
    second_stock = sub(STUB_SECOND);
    unsigned int sub0_stock = sub(0);

    memcpy(flash + STUB_AT, stub, sizeof stub);
    write_word(REDIRECT, PATCHED_WORD);
    patched_crc = whole();
    sub_patched = sub(STUB_AT);
    second_patched = sub(STUB_SECOND);
    sub0_patched = sub(0);

    write_word(REDIRECT, STOCK_WORD);
    uninstalled_crc = whole();

    memcpy(flash + STUB_AT, old_stub, sizeof old_stub);
    memset(flash + STUB_SECOND, 0xff, SUB);
    write_word(REDIRECT, PATCHED_WORD);
    old_sub = sub(STUB_AT);
    old_patched = whole();
    write_word(REDIRECT, STOCK_WORD);
    old_uninstalled = whole();

    unsigned char repair[BLOCK];
    memset(repair, 0xff, BLOCK);
    unsigned int patched_word = PATCHED_WORD;
    memcpy(repair + REDIRECT, &patched_word, 4);
    memcpy(repair + STUB_AT, stub, sizeof stub);
    memset(repair + STUB_AT, 0xff, SUB);
    unsigned int repair_crc = x70_crc32(repair, BLOCK);
    image = (struct SdAutostart_Image){
        .blockBytes = sizeof flash, .stockCrc = stock_crc, .patchedCrc = patched_crc,
        .uninstalledCrc = uninstalled_crc,
        .redirectOffset = REDIRECT, .stockWord = STOCK_WORD, .patchedWord = PATCHED_WORD,
        .stubOffset = STUB_AT, .stubBytes = sizeof stub, .subsectorBytes = SUB,
        .stubSecondOffset = STUB_SECOND,
        .sub0StockCrc = sub0_stock, .sub0PatchedCrc = sub0_patched,
        .stubSubStockCrc = sub_stock, .stubSubPatchedCrc = sub_patched,
        .stubSecondStockCrc = second_stock, .stubSecondPatchedCrc = second_patched,
        .stubRepairCrc = repair_crc,
        .stub = stub,
        .legacy = {{old_sub, old_uninstalled, old_patched, 0u}},
    };
}

static void reset(void)
{
    writes = failAt = stopAt = 0;
    partial = 0;
    firstHalfOnly = 0;
    firstHalfBytes = 0;
    memset(order, 0, sizeof order);
}

static int expect(int condition, const char *what)
{
    if (!condition) fprintf(stderr, "FAIL %s\n", what);
    return !condition;
}

static int install_from_stock(void)
{
    int before = -1, after = -1, failed = 0;
    reset();
    memset(flash, 0xff, sizeof flash);
    write_word(REDIRECT, STOCK_WORD);
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0, "stock install result");
    failed |= expect(before == SdAutostart_State_STOCK && after == SdAutostart_State_PATCHED, "stock install states");
    failed |= expect(writes >= 2 && order[0] == STUB_SECOND && order[1] == STUB_AT, "second subsector first");
    failed |= expect(whole() == patched_crc, "stock install image");
    return failed;
}

static void seed_v7(void)
{
    memset(flash, 0xff, sizeof flash);
    memcpy(flash + STUB_AT, old_stub, sizeof old_stub);
    write_word(REDIRECT, PATCHED_WORD);
}

static int upgrade_from_v7(void)
{
    int before = -1, after = -1, failed = 0;
    reset();
    seed_v7();
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0, "v7 upgrade result");
    failed |= expect(before == SdAutostart_State_LEGACY_PATCHED && after == SdAutostart_State_PATCHED,
                     "v7 upgrade states");
    failed |= expect(order[0] == STUB_SECOND && order[1] == STUB_AT, "v7 upgrade order");
    failed |= expect(whole() == patched_crc, "v7 upgrade image");
    return failed;
}

static int interrupted_after_second(void)
{
    int before = -1, after = -1, failed = 0;
    reset();
    seed_v7();
    failAt = 2;   /* the second write (0x1000) fails: power loss */
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) != 0, "interrupted upgrade reports failure");
    failed |= expect(sub(STUB_AT) == old_sub, "old stub's first subsector survives");
    failed |= expect(sub(STUB_SECOND) == second_patched, "new second subsector is written");
    /* The camera boots the old stub; the next start resumes the upgrade. */
    reset();
    SdAutostart_test_reset();   /* the next power-on */
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0, "resumed upgrade result");
    failed |= expect(before == SdAutostart_State_LEGACY_PATCHED && after == SdAutostart_State_PATCHED,
                     "resumed upgrade states");
    failed |= expect(whole() == patched_crc, "resumed upgrade image");
    return failed;
}

static int interrupted_before_first(void)
{
    int before = -1, after = -1, failed = 0;
    unsigned char second[SUB];
    reset();
    seed_v7();
    /* The state of an upgrade stopped after the second subsector: the old
     * first half erased, the redirect patched, the new second half written. */
    memset(flash + STUB_AT, 0xff, SUB);
    write_word(REDIRECT, PATCHED_WORD);
    memset(second, 0xff, SUB);
    unsigned int second_bytes = sizeof stub - SUB;
    if (second_bytes > SUB) second_bytes = SUB;
    memcpy(second, stub + SUB, second_bytes);
    memcpy(flash + STUB_SECOND, second, SUB);
    unsigned char seen[BLOCK];
    memcpy(seen, flash, BLOCK);
    memset(seen + STUB_AT, 0xff, SUB);
    unsigned int observed = x70_crc32(seen, BLOCK);
    (void)observed;
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0, "incomplete install is repaired");
    failed |= expect(before == SdAutostart_State_INCOMPLETE && after == SdAutostart_State_PATCHED,
                     "incomplete install states");
    failed |= expect(whole() == patched_crc, "incomplete install image");
    return failed;
}

/* A power loss while 0x1000 is written: erase only, then N programmed bytes.
 * The block also has the new second half; the first is erased or partial. */
static void seed_first_half_lost(unsigned int bytes, int fresh)
{
    unsigned char second[SUB];
    seed_v7();
    memset(flash, 0xff, BLOCK);
    write_word(REDIRECT, fresh ? STOCK_WORD : PATCHED_WORD);
    memset(second, 0xff, SUB);
    unsigned int second_bytes = sizeof stub - SUB;
    if (second_bytes > SUB) second_bytes = SUB;
    memcpy(second, stub + SUB, second_bytes);
    memcpy(flash + STUB_SECOND, second, SUB);
    if (bytes)
        memcpy(flash + STUB_AT, stub, bytes);
}

static int repair_after_first_half_loss(unsigned int bytes, int fresh)
{
    int before = -1, after = -1, failed = 0;
    reset();
    seed_first_half_lost(bytes, fresh);
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0, "repair result");
    failed |= expect(before == SdAutostart_State_INCOMPLETE && after == SdAutostart_State_PATCHED,
                     "repair states");
    failed |= expect(whole() == patched_crc, "repair image");
    return failed;
}

static int interrupted_first_half(void)
{
    int failed = 0;
    static const unsigned int bytes[] = {0, 1, 512, 2048, 4095};
    for (unsigned int index = 0; index < sizeof bytes / sizeof bytes[0]; ++index) {
        failed |= repair_after_first_half_loss(bytes[index], 0);
        failed |= repair_after_first_half_loss(bytes[index], 1);
    }
    return failed;
}

static void seed_v7_uninstalled(void)
{
    memset(flash, 0xff, BLOCK);
    memcpy(flash + STUB_AT, old_stub, sizeof old_stub);
    write_word(REDIRECT, STOCK_WORD);
}

static int cycles(void)
{
    int before = -1, after = -1, failed = 0;
    /* v8 install -> deactivate -> install. */
    reset();
    memset(flash, 0xff, BLOCK);
    write_word(REDIRECT, STOCK_WORD);
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0 && after == SdAutostart_State_PATCHED,
                     "cycle install");
    failed |= expect(SdAutostart_apply(&image, 0, &before, &after) == 0 && after == SdAutostart_State_UNINSTALLED,
                     "cycle deactivate");
    failed |= expect(whole() == uninstalled_crc, "cycle uninstalled image");
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0 && whole() == patched_crc,
                     "cycle reinstall");
    /* v7 uninstalled -> v8 install. */
    reset();
    seed_v7_uninstalled();
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0, "v7 uninstalled install");
    failed |= expect(before == SdAutostart_State_LEGACY_UNINSTALLED && whole() == patched_crc,
                     "v7 uninstalled states");
    /* v8 deactivate after an upgrade from v7: the v7 stub stays, its
     * uninstalled image is the target. */
    reset();
    seed_v7();
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) == 0 && whole() == patched_crc,
                     "upgrade for deactivate");
    failed |= expect(SdAutostart_apply(&image, 0, &before, &after) == 0, "upgrade deactivate");
    failed |= expect(before == SdAutostart_State_PATCHED && whole() == uninstalled_crc,
                     "upgrade deactivate image");
    return failed;
}

static int partial_second_subsector(void)
{
    int before = -1, after = -1, failed = 0;
    reset();
    seed_v7();
    partial = 1;
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) != 0, "partial second subsector is refused");
    failed |= expect(sub(STUB_AT) == old_sub, "v7 first subsector intact after a partial second one");
    reset();
    failed |= expect(SdAutostart_apply(&image, 1, &before, &after) != 0, "a partial second subsector stays refused");
    return failed;
}

int main(void)
{
    prepare_image();
    int failed = 0;
    failed |= install_from_stock();
    failed |= upgrade_from_v7();
    failed |= interrupted_after_second();
    failed |= interrupted_before_first();
    failed |= interrupted_first_half();
    failed |= cycles();
    failed |= partial_second_subsector();
    return failed ? 1 : 0;
}
