/* Install or remove SD autostart once, from the stock UI task in REC.
 *
 * The SD card's FMPATCH.BIN carries this program. It writes only the first three 4 KiB
 * subsectors of flash block 0. Subsector 0 holds stock stage 1 and the header the SD boot v2
 * loader needs, so it is never erased: its one changed word only clears bits. The other two
 * are erased in stock and hold the autostart stub.
 *
 * The stub is written and read back before the redirect. Restart the install card to finish
 * a recognized partial install. The rear lamp shows orange while it works, then green when
 * the block is as requested or red when the change was refused or failed. */
#include "x70_checksum.h"
#include "card_bindings.generated.h"

extern int nor_flash_write(unsigned int flash_address, const void *source, unsigned int bytes, int mode);
extern int flash_read_wait(void *destination, unsigned int flash_address, unsigned int bytes, unsigned int mode);
extern volatile unsigned int nor_flash_ready;
extern volatile unsigned int nor_flash_sector_size;

#define REG(address) (*(volatile unsigned int *)(address))
#define SECTOR 0x1000u
#define WORDS (SECTOR / 4u)
#define FLASH_READY 0x77666555u
#define POLLED 0
#define SETTLE_CALLS 8u

enum { NOT_READY = -1, READ_FAILED = -2, UNKNOWN_BLOCK = -3, NEEDS_ERASE = -4, WRITE_FAILED = -5,
       VERIFY_FAILED = -6 };

/* Read by the emulator checks. phase: 0 before the change, 1 during it, 2 when it is finished. */
volatile struct { unsigned int phase; int result; unsigned int writes; } fm_card_status;

static unsigned int buffer[WORDS] __attribute__((aligned(64)));
static unsigned int wanted[WORDS] __attribute__((aligned(64)));

static void lamp(unsigned int on)
{
    REG(FM_LAMP_PORT) = (FM_LAMP_GREEN | FM_LAMP_RED) << 16 | on;
    REG(FM_LAMP_PORT + 4) = (FM_LAMP_GREEN | FM_LAMP_RED) << 16 | FM_LAMP_GREEN | FM_LAMP_RED;
}

static int read_sector(unsigned int index)
{
    /* A read the driver skips leaves this pattern, which no checked state matches. */
    for (unsigned int i = 0; i < WORDS; i++) buffer[i] = 0xa5a5a5a5u;
    return flash_read_wait(buffer, FM_FLASH + index * SECTOR, SECTOR, POLLED) == 0;
}

static unsigned int stub_word(unsigned int index, unsigned int i)
{
    unsigned int word = (index - 1) * WORDS + i;
    return word < FM_STUB_WORDS ? fm_stub[word] : 0xffffffffu;
}

/* Install programs 2 then 1, in increasing address order within each subsector.
 * Accept an exact prefix, at most one unfinished word and an erased remainder.
 * Checking bits alone would accept arbitrary data where the stub contains zeros. */
static int check_stub(unsigned int redirect, unsigned int crc[3])
{
    int unfinished = 0;
    for (unsigned int index = 2; index != 0; index--) {
        if (!read_sector(index)) return READ_FAILED;
        crc[index] = x70_crc32(buffer, SECTOR);
        for (unsigned int i = 0; i < WORDS; i++) {
            unsigned int actual = buffer[i], expected = stub_word(index, i);
            if (unfinished || (FM_CARD_REMOVE && redirect == FM_REDIRECT_STOCK)) {
                if (actual != 0xffffffffu) return UNKNOWN_BLOCK;
                continue;
            }
            if (actual == expected) continue;
            /* Removal clears only the branch offset. It can itself be interrupted. */
            if (index == 1 && i == 0 && redirect != FM_REDIRECT_STOCK) {
                if ((actual & expected) == actual && (actual & FM_REMOVED_ENTRY) == FM_REMOVED_ENTRY)
                    continue;
                expected = FM_REMOVED_ENTRY;
            }
            if ((actual & expected) != expected) return UNKNOWN_BLOCK;
            unfinished = 1;
        }
        /* Only subsector 1 can be erased for a reinstall after the redirect. */
        if (index == 2 && unfinished && redirect != FM_REDIRECT_STOCK) return UNKNOWN_BLOCK;
    }
    return 0;
}

/* Refuse a failed or changed reread before passing any data to the stock writer. */
static int write_sector(unsigned int index, unsigned int crc)
{
    unsigned int different = 0, set = 0;
    if (!read_sector(index)) return READ_FAILED;
    if (x70_crc32(buffer, SECTOR) != crc) return UNKNOWN_BLOCK;
    for (unsigned int i = 0; i < WORDS; i++)
        wanted[i] = index == 0 ? buffer[i] : stub_word(index, i);
    if (index == 0) wanted[FM_REDIRECT_WORD] = FM_REDIRECT_PATCHED;
    if (FM_CARD_REMOVE && index == 1) wanted[0] = FM_REMOVED_ENTRY;
    for (unsigned int i = 0; i < WORDS; i++) {
        different |= buffer[i] ^ wanted[i];
        set |= wanted[i] & ~buffer[i];
    }
    if (!different) return 0;
    if (index != 1 && set) return NEEDS_ERASE;
    fm_card_status.writes++;
    if (nor_flash_write(FM_FLASH + index * SECTOR, wanted, SECTOR, POLLED)) return WRITE_FAILED;
    if (!read_sector(index)) return READ_FAILED;
    for (unsigned int i = 0; i < WORDS; i++)
        if (buffer[i] != wanted[i]) return VERIFY_FAILED;
    return 0;
}

static int change(void)
{
    unsigned int redirect, crc[3];
    int status;
    if (nor_flash_ready != FLASH_READY || nor_flash_sector_size != SECTOR) return NOT_READY;
    /* Everything outside the stub and the redirect must be stock. */
    for (unsigned int index = 3; index < FM_BLOCK_BYTES / SECTOR; index++) {
        if (!read_sector(index)) return READ_FAILED;
        for (unsigned int i = 0; i < WORDS; i++)
            if (buffer[i] != 0xffffffffu) return UNKNOWN_BLOCK;
    }
    if (!read_sector(0)) return READ_FAILED;
    crc[0] = x70_crc32(buffer, SECTOR);
    redirect = buffer[FM_REDIRECT_WORD];
    buffer[FM_REDIRECT_WORD] = FM_REDIRECT_STOCK;
    if (x70_crc32(buffer, SECTOR) != FM_SECTOR0_STOCK_CRC) return UNKNOWN_BLOCK;
    /* An interrupted program leaves some of the bits to clear still set. */
    if ((redirect & FM_REDIRECT_STOCK) != redirect || (redirect & FM_REDIRECT_PATCHED) != FM_REDIRECT_PATCHED)
        return UNKNOWN_BLOCK;
    if ((status = check_stub(redirect, crc))) return status;
    if (FM_CARD_REMOVE && redirect == FM_REDIRECT_STOCK) return 0;

    if ((status = write_sector(2, crc[2])) || (status = write_sector(1, crc[1]))) return status;
    return write_sector(0, crc[0]);
}

void fm_card_run(void)
{
    static unsigned int calls;
    if (fm_card_status.phase == 2) {
        lamp(fm_card_status.result ? FM_LAMP_RED : FM_LAMP_GREEN);
        return;
    }
    if (fm_card_status.phase || *(volatile unsigned char *)FM_UI_MODE != FM_UI_MODE_REC) return;
    if (++calls < SETTLE_CALLS) return;
    fm_card_status.phase = 1;
    lamp(FM_LAMP_GREEN | FM_LAMP_RED);
    fm_card_status.result = change();
    fm_card_status.phase = 2;
    lamp(fm_card_status.result ? FM_LAMP_RED : FM_LAMP_GREEN);
}
