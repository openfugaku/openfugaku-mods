#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "sd_autostart.h"
#include "x70_checksum.h"

enum { SECTOR = 4096, BLOCK = 128 * 1024 };
#define FLASH 0xf0000000u

volatile unsigned int nor_flash_ready = 0x77666555u;
volatile unsigned int nor_flash_sector_size = SECTOR;
static unsigned char stock[BLOCK], removed[BLOCK], actual[BLOCK];
static unsigned int writes, offsets[6], erases, sub0_erases;

int flash_read_wait(void *destination, unsigned int address,
                    unsigned int bytes, unsigned int mode)
{
    assert((uintptr_t)destination % 64u == 0 && !mode && bytes == SECTOR);
    assert(address >= FLASH && address - FLASH <= BLOCK - SECTOR);
    memcpy(destination, actual + (address - FLASH), bytes);
    return 0;
}

int nor_flash_write(unsigned int address, const void *source,
                    unsigned int bytes, int mode)
{
    unsigned int offset = address - FLASH;
    assert((offset == 0 || offset == SECTOR || offset == 2u * SECTOR) && (uintptr_t)source % 64u == 0);
    assert(writes < 6);
    offsets[writes++] = offset;
    assert(bytes == SECTOR && !mode);
    const unsigned char *target = source;
    for (unsigned int i = 0; i < bytes; ++i) {
        if (target[i] & ~actual[offset + i]) {
            ++erases;
            if (offset == 0) ++sub0_erases;
            memset(actual + offset, 0xff, bytes);
            break;
        }
    }
    for (unsigned int i = 0; i < bytes; ++i) actual[offset + i] &= target[i];
    return 0;
}

static void check_upgrade(struct SdAutostart_Image image, unsigned int version)
{
    static unsigned char stub[] = {0xce, 0xba, 0xa5, 0x5a};
    unsigned char patchedSector[SECTOR];
    int before, after;
    image.stubOffset = SECTOR;
    image.redirectOffset = 0;
    image.stubBytes = sizeof(stub);
    image.stub = stub;
    image.stockWord = 0x39261300u;
    image.patchedWord = 0xeb0003f3u;
    memcpy(patchedSector, stock, SECTOR);
    patchedSector[0] = 0xf3;
    patchedSector[1] = 0x03;
    patchedSector[2] = 0;
    patchedSector[3] = 0xeb;
    image.sub0PatchedCrc = x70_crc32(patchedSector, SECTOR);
    image.stubSubStockCrc = x70_crc32(stock + SECTOR, SECTOR);
    image.legacy[version].stubSubCrc = x70_crc32(removed + SECTOR, SECTOR);
    image.legacy[version].uninstalledCrc = x70_crc32(removed, BLOCK);
    image.legacy[version].patchedCrc = x70_crc32_update(image.sub0PatchedCrc, removed + SECTOR, BLOCK - SECTOR);
    memcpy(actual, stock, BLOCK);
    memcpy(actual + SECTOR, stub, sizeof(stub));
    image.stubSubPatchedCrc = x70_crc32(actual + SECTOR, SECTOR);
    image.uninstalledCrc = x70_crc32(actual, BLOCK);
    memcpy(actual, patchedSector, SECTOR);
    image.patchedCrc = x70_crc32(actual, BLOCK);

    /* A live legacy redirect must first be restored to MANUAL. */
    memcpy(actual + SECTOR, removed + SECTOR, BLOCK - SECTOR);
    writes = erases = 0;
    assert(SdAutostart_apply(&image, 1, &before, &after) == SdAutostart_Error_UNRECOGNIZED_BLOCK);
    assert(before == SdAutostart_State_LEGACY_PATCHED && !writes);
    assert(!SdAutostart_apply(&image, 0, &before, &after));
    assert(after == SdAutostart_State_LEGACY_UNINSTALLED && writes == 1 && offsets[0] == 0);
    assert(!memcmp(actual, removed, BLOCK));

    writes = erases = 0;
    assert(SdAutostart_needsWrite(&image, 1, &before) && before == SdAutostart_State_LEGACY_UNINSTALLED);
    assert(!SdAutostart_apply(&image, 1, &before, &after));
    assert(writes == 2 && offsets[0] == SECTOR && offsets[1] == 0 && erases == 2);
    assert(after == SdAutostart_State_PATCHED);
    assert(!SdAutostart_apply(&image, 1, &before, &after) && writes == 2);

    writes = erases = 0;
    assert(!SdAutostart_apply(&image, 0, &before, &after));
    assert(writes == 1 && offsets[0] == 0 && after == SdAutostart_State_UNINSTALLED);

    memcpy(actual, stock, BLOCK);
    writes = erases = 0;
    assert(!SdAutostart_apply(&image, 1, &before, &after));
    assert(after == SdAutostart_State_PATCHED && before == SdAutostart_State_STOCK);
    assert(writes == 2 && offsets[0] == SECTOR && offsets[1] == 0 && erases == 1);

    memcpy(actual, removed, BLOCK);
    actual[SECTOR + 3] ^= 1;
    writes = erases = 0;
    assert(SdAutostart_apply(&image, 1, &before, &after) == SdAutostart_Error_UNRECOGNIZED_BLOCK);
    assert(!writes && !erases);
}

static void check_copy_loop(void)
{
    static unsigned char stub[SECTOR + 16];
    static unsigned char leg_v8[SECTOR + 8];
    unsigned char sub0_stock[SECTOR], sub0_cl[SECTOR], sub0_leg[SECTOR];
    unsigned char base_block[BLOCK], patched_block[BLOCK], uninstalled_block[BLOCK];
    unsigned char leg_uninst_block[BLOCK], leg_patched_block[BLOCK];
    struct SdAutostart_Image image;
    int before, after, st;
    const unsigned int cl_off = 0x1d8u, cl_stock = 0x1afffffbu, cl_patched = 0x1a000388u;
    const unsigned int leg_off = 0x2cu, leg_stock = 0xeb000063u, leg_patched = 0xeb0003f3u;
    const unsigned int entry_word = 0xea000009u, removed_word = 0xea000000u;

    memset(&image, 0, sizeof(image));
    for (unsigned int i = 0; i < SECTOR; ++i) sub0_stock[i] = (unsigned char)(i * 13u);
    memcpy(sub0_stock + leg_off, &leg_stock, 4);
    memcpy(sub0_stock + cl_off, &cl_stock, 4);
    memcpy(sub0_cl, sub0_stock, SECTOR);
    memcpy(sub0_cl + cl_off, &cl_patched, 4);
    memcpy(sub0_leg, sub0_stock, SECTOR);
    memcpy(sub0_leg + leg_off, &leg_patched, 4);

    for (unsigned int i = 0; i < sizeof(stub); ++i) stub[i] = (unsigned char)(0x20u + i * 5u);
    memcpy(stub, &entry_word, 4);
    for (unsigned int i = 0; i < sizeof(leg_v8); ++i) leg_v8[i] = (unsigned char)(0x70u + i * 3u);

    memset(base_block, 0xff, BLOCK);
    memcpy(base_block, sub0_stock, SECTOR);
    memcpy(patched_block, base_block, BLOCK);
    memcpy(patched_block, sub0_cl, SECTOR);
    memcpy(patched_block + SECTOR, stub, sizeof(stub));
    memcpy(uninstalled_block, patched_block, BLOCK);
    memcpy(uninstalled_block + SECTOR, &removed_word, 4);

    memcpy(leg_uninst_block, base_block, BLOCK);
    memcpy(leg_uninst_block + SECTOR, leg_v8, sizeof(leg_v8));
    memcpy(leg_patched_block, leg_uninst_block, BLOCK);
    memcpy(leg_patched_block, sub0_leg, SECTOR);

    unsigned char stock0_stub[BLOCK], stock0_removed[BLOCK];
    memcpy(stock0_stub, patched_block, BLOCK);
    memcpy(stock0_stub, sub0_stock, SECTOR);
    memcpy(stock0_removed, uninstalled_block, BLOCK);
    memcpy(stock0_removed, sub0_stock, SECTOR);

    image.blockBytes = BLOCK;
    image.subsectorBytes = SECTOR;
    image.stockCrc = x70_crc32(base_block, BLOCK);
    image.patchedCrc = x70_crc32(patched_block, BLOCK);
    image.uninstalledCrc = x70_crc32(uninstalled_block, BLOCK);
    image.redirectOffset = cl_off;
    image.stockWord = cl_stock;
    image.patchedWord = cl_patched;
    image.stubOffset = SECTOR;
    image.stubBytes = sizeof(stub);
    image.stub = stub;
    image.stubSecondOffset = 2u * SECTOR;
    image.sub0StockCrc = x70_crc32(sub0_stock, SECTOR);
    image.sub0PatchedCrc = x70_crc32(sub0_cl, SECTOR);
    image.stubSubStockCrc = x70_crc32(base_block + SECTOR, SECTOR);
    image.stubSubPatchedCrc = x70_crc32(patched_block + SECTOR, SECTOR);
    image.stubSecondStockCrc = x70_crc32(base_block + 2u * SECTOR, SECTOR);
    image.stubSecondPatchedCrc = x70_crc32(patched_block + 2u * SECTOR, SECTOR);
    image.stubEntryWord = entry_word;
    image.removedEntryWord = removed_word;
    image.stubSubRemovedCrc = x70_crc32(uninstalled_block + SECTOR, SECTOR);
    image.stock0StubCrc = x70_crc32(stock0_stub, BLOCK);
    image.stock0RemovedStubCrc = x70_crc32(stock0_removed, BLOCK);
    image.legacyRedirectOffset = leg_off;
    image.legacyStockWord = leg_stock;
    image.legacyPatchedWord = leg_patched;
    image.sub0LegacyPatchedCrc = x70_crc32(sub0_leg, SECTOR);
    image.legacy[7].stubSubCrc = x70_crc32(leg_uninst_block + SECTOR, SECTOR);
    image.legacy[7].stubSecondCrc = x70_crc32(leg_uninst_block + 2u * SECTOR, SECTOR);
    image.legacy[7].uninstalledCrc = x70_crc32(leg_uninst_block, BLOCK);
    image.legacy[7].patchedCrc = x70_crc32(leg_patched_block, BLOCK);

    /* 1. Stock -> install: ZERO erases anywhere, subsector 0 never erased. */
    memcpy(actual, base_block, BLOCK);
    assert(SdAutostart_settled(&image, 0, &st) && st == SdAutostart_State_STOCK);
    assert(!SdAutostart_settled(&image, 1, &st));
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_apply(&image, 1, &before, &after));
    assert(before == SdAutostart_State_STOCK && after == SdAutostart_State_PATCHED);
    assert(writes == 3 && offsets[0] == 2u * SECTOR && offsets[1] == SECTOR && offsets[2] == 0);
    assert(erases == 0 && sub0_erases == 0);
    assert(!memcmp(actual, patched_block, BLOCK));

    /* 2. Patched -> remove: bit-clear only at stub subsector 1, ZERO erases, subsector 0 untouched. */
    assert(SdAutostart_settled(&image, 1, &st) && st == SdAutostart_State_PATCHED);
    assert(!SdAutostart_settled(&image, 0, &st));
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_apply(&image, 0, &before, &after));
    assert(before == SdAutostart_State_PATCHED && after == SdAutostart_State_UNINSTALLED);
    assert(writes == 1 && offsets[0] == SECTOR && erases == 0 && sub0_erases == 0);
    assert(!memcmp(actual, uninstalled_block, BLOCK));

    /* 3. Removed -> re-install: rewrites ONLY subsector 1; subsector 0 untouched. */
    assert(SdAutostart_settled(&image, 0, &st) && st == SdAutostart_State_UNINSTALLED);
    assert(!SdAutostart_settled(&image, 1, &st));
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_apply(&image, 1, &before, &after));
    assert(before == SdAutostart_State_UNINSTALLED && after == SdAutostart_State_PATCHED);
    assert(writes == 1 && offsets[0] == SECTOR && erases == 1 && sub0_erases == 0);
    assert(!memcmp(actual, patched_block, BLOCK));

    /* 4. Legacy v8 (0x2c, 2-subsector) -> remove -> install: ZERO subsector 0 erases! */
    memcpy(actual, leg_patched_block, BLOCK);
    assert(SdAutostart_settled(&image, 1, &st) && st == SdAutostart_State_LEGACY_PATCHED);
    assert(!SdAutostart_settled(&image, 0, &st));
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_apply(&image, 0, &before, &after));
    assert(before == SdAutostart_State_LEGACY_PATCHED && after == SdAutostart_State_LEGACY_UNINSTALLED);
    assert(writes == 1 && offsets[0] == 0 && erases == 0 && sub0_erases == 0);

    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_apply(&image, 1, &before, &after));
    assert(before == SdAutostart_State_LEGACY_UNINSTALLED && after == SdAutostart_State_PATCHED);
    assert(writes == 3 && offsets[0] == 2u * SECTOR && offsets[1] == SECTOR && offsets[2] == 0);
    assert(sub0_erases == 0);
    assert(!memcmp(actual, patched_block, BLOCK));

    /* 5. Direct legacy v8 patched -> install upgrade: ZERO subsector 0 erases! */
    memcpy(actual, leg_patched_block, BLOCK);
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_apply(&image, 1, &before, &after));
    assert(before == SdAutostart_State_LEGACY_PATCHED && after == SdAutostart_State_PATCHED);
    assert(writes == 4 && offsets[0] == 0 && offsets[1] == 2u * SECTOR && offsets[2] == SECTOR && offsets[3] == 0);
    assert(sub0_erases == 0);
    assert(!memcmp(actual, patched_block, BLOCK));

    /* 6. SdAutostart_restoreStock leaves subsector 0 alone on a healthy block: an installed stub is
     * removed by clearing its entry word, a removed one and a stock block are left as they are. */
    memcpy(actual, patched_block, BLOCK);
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_restoreStock(&image, sub0_stock));
    assert(writes == 1 && offsets[0] == SECTOR && !erases && !memcmp(actual, uninstalled_block, BLOCK));
    assert(!SdAutostart_restoreStock(&image, sub0_stock));
    assert(writes == 1 && !memcmp(actual, uninstalled_block, BLOCK));
    memcpy(actual, base_block, BLOCK);
    assert(!SdAutostart_restoreStock(&image, sub0_stock));
    assert(writes == 1 && !memcmp(actual, base_block, BLOCK));

    /* An old live redirect is cleared in place, without an erase. */
    memcpy(actual, leg_patched_block, BLOCK);
    writes = erases = sub0_erases = 0;
    assert(!SdAutostart_restoreStock(&image, sub0_stock));
    assert(writes == 1 && offsets[0] == 0 && !erases && !memcmp(actual, leg_uninst_block, BLOCK));

    /* 7. A damaged subsector 0 is written back, over the installed stub and over the removed one. */
    for (int installed = 0; installed < 2; ++installed) {
        for (int erased = 0; erased < 2; ++erased) {
            memcpy(actual, installed ? patched_block : uninstalled_block, BLOCK);
            if (erased) memset(actual, 0xff, SECTOR);
            else actual[0x40] ^= 0xff;
            writes = erases = sub0_erases = 0;
            assert(!SdAutostart_restoreStock(&image, sub0_stock));
            assert(writes == 1 && offsets[0] == 0 && sub0_erases == !erased);
            assert(!memcmp(actual, installed ? stock0_stub : stock0_removed, BLOCK));
            /* The result is readable as restored: a second press writes nothing. */
            assert(!SdAutostart_restoreStock(&image, sub0_stock));
            assert(writes == 1);
        }
    }

    /* Damage outside subsector 0 is refused without a write. */
    memcpy(actual, patched_block, BLOCK);
    actual[0x40] ^= 0xff;
    actual[BLOCK - 1] ^= 1;
    writes = 0;
    assert(SdAutostart_restoreStock(&image, sub0_stock) == SdAutostart_Error_UNRECOGNIZED_BLOCK && !writes);
}

int main(void)
{
    struct SdAutostart_Image image = {.blockBytes = BLOCK, .subsectorBytes = SECTOR};
    for (unsigned int i = 0; i < SECTOR; ++i) stock[i] = (unsigned char)(i * 19u);
    memset(stock + SECTOR, 0xff, BLOCK - SECTOR);
    memcpy(removed, stock, BLOCK);
    memset(removed + SECTOR, 0x31, 828);
    image.stockCrc = x70_crc32(stock, BLOCK);
    image.uninstalledCrc = x70_crc32(removed, BLOCK);
    image.sub0StockCrc = x70_crc32(stock, SECTOR);

    memcpy(actual, removed, BLOCK);
    memset(actual, 0xff, SECTOR);
    assert(SdAutostart_restoreStock(&image, removed + SECTOR) == SdAutostart_Error_SUBSECTOR_MISMATCH);
    assert(!writes);
    actual[SECTOR * 2] ^= 1;
    assert(SdAutostart_restoreStock(&image, stock) == SdAutostart_Error_UNRECOGNIZED_BLOCK);
    assert(!writes);
    actual[SECTOR * 2] ^= 1;
    assert(!SdAutostart_restoreStock(&image, stock));
    assert(writes == 1 && !memcmp(actual, removed, BLOCK));
    assert(!SdAutostart_restoreStock(&image, stock));
    assert(writes == 1);
    check_upgrade(image, 0);
    check_upgrade(image, 1);
    check_upgrade(image, 2);
    check_upgrade(image, 3);
    check_upgrade(image, 4);
    check_upgrade(image, 5);
    check_copy_loop();
    return 0;
}
