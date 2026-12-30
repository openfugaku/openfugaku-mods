/* After the stock initializer, with DRAM up and the reset stage at RAM 0: read FUJIMOD.BIN from
 * the SD card and install it. Any failure blinks red (as often as the sdb2_error) and returns,
 * so the camera starts stock. */
#include "sdb2.h"
#include "board.h"
#include "sd_card.h"
#include "x70_fatfs.h"

static struct sd_card card;
static struct x70_fatfs volume;
static FIL file;
static struct x70_fatfs_block_device device;
/* A body with a small SRAM window (X-E5: 0x7800 bytes) builds with a smaller read buffer. */
#ifndef SDB2_BOUNCE_BYTES
#define SDB2_BOUNCE_BYTES 4096
#endif
static uint8_t bounce[SDB2_BOUNCE_BYTES] __attribute__((aligned(64)));

uint64_t sdb2_call_initializer(void)
{
    return ((uint64_t (*)(void))(uintptr_t)sdb2_binding.initializer)();
}

/* Milliseconds, on the setup's counted delay. */
static void delay(void *context, uint32_t milliseconds)
{
    (void)context;
    ((void (*)(uint32_t))(uintptr_t)sdb2_binding.delay)(milliseconds * 1000u);
}

static int read_blocks(void *context, uint32_t lba, uint32_t sectors, void *buffer)
{
    (void)context;
    return sd_card_read_blocks(setup_sd_board_host(), &card, lba, sectors, buffer,
                              (uint32_t)sdb2_binding.poll_limit, delay, 0, 0, 0);
}

static int initialize_card(void)
{
    if (sdb2_card_start(&card, delay) || card.sector_count > UINT32_MAX)
        return -1;
    device.sector_count = (uint32_t)card.sector_count;
    device.read = read_blocks;
    return x70_fatfs_mount(&volume, &device);
}

/* Leave no interrupt source armed for the stock SD driver. */
static void quiesce(void)
{
    uintptr_t host = setup_sd_board_host();
    *(volatile uint32_t *)(host + 0x38) = 0;
    *(volatile uint32_t *)(host + 0x30) = UINT32_MAX;
    __asm__ volatile("dsb sy" : : : "memory");
}

static int stage_file(const struct sdb2_binding *b, uint64_t *length)
{
    if (initialize_card()) return SDB2_CARD;
    if (f_open(&file, "FUJIMOD.BIN", FA_READ)) return SDB2_FILE;
    uint64_t size = f_size(&file);
    if (size > b->staging_size || size & 3) return SDB2_FILE;
    for (uint64_t done = 0; done < size;) {
        UINT received = 0;
        if (f_read(&file, bounce, sizeof(bounce), &received) || !received || received & 3
                || received > size - done)
            return SDB2_FILE;
        for (UINT at = 0; at < received; at += 4)
            sdb2_store32(b->staging_address + done + at, *(const uint32_t *)(bounce + at));
        done += received;
    }
    *length = size;
    return SDB2_OK;
}

#ifdef SDB2_STAGE_FILES
/* Copy each requested file to its DRAM, read by whole clusters straight into place. The
 * descriptor's magic is cleared first and written last: a file that is missing, empty, too large
 * or not read to its end leaves no descriptor, and the resident image then reads the card
 * itself. Nothing here can fail the start. */
static void stage_requests(const struct sdb2_stage_table *table)
{
    for (uint32_t n = 0; table && n < table->count; ++n) {
        const struct sdb2_stage_request *r = &table->requests[n];
        uintptr_t at = (uintptr_t)r->address, data = at + sizeof(struct FM_Xp5StagedFile);
        sdb2_store32(at, 0);
        if (f_open(&file, r->path, FA_READ)) continue;
        uint64_t size = f_size(&file);
        if (!size || size > r->capacity - sizeof(struct FM_Xp5StagedFile)) continue;
        uint32_t length = (uint32_t)size, padded = (length + 3) & ~3u, done = 0;
        sdb2_store32(data + padded - 4, 0);
        while (done < length) {
            UINT received = 0, want = length - done > 0x8000 ? 0x8000 : length - done;
            if (f_read(&file, (void *)(data + done), want, &received) || received != want) break;
            done += received;
        }
        if (done != length) continue;
        uint32_t sum = 0;
        for (uint32_t word = 0; word < padded; word += 4)
            sum = FM_Xp5StagedFile_sum(sum, sdb2_load32(data + word));
        const struct FM_Xp5StagedFile staged = {
            .version = FM_XP5_STAGED_FILE_VERSION, .length = length, .sum = sum,
            .capacity = r->capacity, .complement = ~length,
        };
        for (size_t word = 4; word < sizeof(staged); word += 4)
            sdb2_store32(at + word, ((const uint32_t *)&staged)[word / 4]);
        sdb2_store32(at, FM_XP5_STAGED_FILE_MAGIC);
    }
}
#endif

void sdb2_load(void)
{
    const struct sdb2_binding *b = (const struct sdb2_binding *)&sdb2_binding;
    uint64_t el, sctlr, length = 0;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el != 12) return;
    __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr));
    /* Physical, uncached accesses: what the install's maintenance assumes. */
    if (sctlr & 0x1005) return;
    sdb2_lamp_prepare(b);
    sdb2_lamp(b, 1, 0);
    int result = stage_file(b, &length);
#ifdef SDB2_STAGE_FILES
    /* The install touches no SD register, so the card is still there for the staged files. */
    if (result == SDB2_OK) {
        result = sdb2_install(b, (const uint8_t *)(uintptr_t)b->staging_address, length);
        if (result == SDB2_OK)
            stage_requests(sdb2_stage_table((const uint8_t *)(uintptr_t)b->staging_address));
    }
    quiesce();
#else
    quiesce();
    if (result == SDB2_OK)
        result = sdb2_install(b, (const uint8_t *)(uintptr_t)b->staging_address, length);
#endif
    for (unsigned repeat = 0; result && repeat < 3; ++repeat) {
        for (int n = 0; n < result; ++n) {
            sdb2_lamp(b, 0, 1);
            delay(0, 400);
            sdb2_lamp(b, 0, 0);
            delay(0, 400);
        }
        delay(0, 1000);
    }
    sdb2_lamp(b, 0, 0);
}
