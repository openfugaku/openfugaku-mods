/* Guest-side entry points for tests/test_driver.py. Arguments and guest
 * buffers live in DRAM chosen by the host; no test value is compiled in. */
#include "fm_event.h"
#include <stdint.h>
#include "x70mod.h"
#include "fm_sd_fatfs.h"

static struct FM_SDHost fixture_sd;
static struct x70_fatfs fixture_fs;
static struct x70_fatfs_block_device fixture_device;
static FIL fixture_file;
static uint32_t fixture_delays;

static void fixture_delay(void *context, uint32_t units)
{
    (void)context;
    fixture_delays += units == 0 ? 1u : units;
}

int fixture_configure(uint32_t base, uint32_t initialization_clock,
                      uint32_t transfer_clock, uint32_t poll_limit)
{
    return FM_SDHost_configure(&fixture_sd, (uintptr_t)base,
                            (uint16_t)initialization_clock,
                            (uint16_t)transfer_clock, poll_limit,
                            fixture_delay, 0);
}

int fixture_initialize(void)
{
    return FM_SDHost_initialize(&fixture_sd);
}

static void fixture_parent_clock(void *context, int fast)
{
    volatile uint32_t *value = context;
    *value = (uint32_t)fast;
}

int fixture_high_speed(uint32_t parent)
{
    return FM_SDHost_high_speed(&fixture_sd, 0, fixture_parent_clock,
                              (void *)(uintptr_t)parent);
}

int fixture_resume(void)
{
    uint16_t rca = fixture_sd.rca;
    uint32_t sectors = fixture_sd.sector_count;
    int result = fixture_configure((uint32_t)fixture_sd.base,
                                   fixture_sd.initialization_clock,
                                   fixture_sd.transfer_clock, fixture_sd.poll_limit);
    return result == FM_SD_OK ? FM_SDHost_resume(&fixture_sd, rca, sectors) : result;
}

/* Adopt the card fixture_initialize left selected, as stage 2 adopts the
 * card the boot ROM's loader left. */
int fixture_adopt(void)
{
    int result = fixture_configure((uint32_t)fixture_sd.base,
                                   fixture_sd.initialization_clock,
                                   fixture_sd.transfer_clock, fixture_sd.poll_limit);
    return result == FM_SD_OK ? FM_SDHost_adopt(&fixture_sd) : result;
}

/* Each reported part: its address, length and the host's present state,
 * whose DAT-inhibit bit shows whether the next part was transferring. */
static volatile uint32_t *fixture_observed;

static void fixture_observe(void *context, const void *data, uint32_t bytes)
{
    uint32_t count = fixture_observed[0];
    (void)context;
    if (count < 16u) {
        fixture_observed[1 + 3 * count] = (uint32_t)(uintptr_t)data;
        fixture_observed[2 + 3 * count] = bytes;
        fixture_observed[3 + 3 * count] =
            *(volatile uint32_t *)(fixture_sd.base + 0x24u);
    }
    fixture_observed[0] = count + 1u;
}

int fixture_read_observed(uint32_t lba, uint32_t sectors, uint32_t buffer,
                          uint32_t log)
{
    int result;
    fixture_observed = (volatile uint32_t *)(uintptr_t)log;
    fixture_observed[0] = 0;
    fixture_sd.received = fixture_observe;
    fixture_sd.received_context = 0;
    result = FM_SDHost_read(&fixture_sd, lba, sectors, (void *)(uintptr_t)buffer);
    fixture_sd.received = 0;
    return result;
}

int fixture_read(uint32_t lba, uint32_t sectors, uint32_t buffer)
{
    return FM_SDHost_read(&fixture_sd, lba, sectors,
                       (void *)(uintptr_t)buffer);
}

int fixture_write(uint32_t lba, uint32_t sectors, uint32_t buffer)
{
    return FM_SDHost_write(&fixture_sd, lba, sectors,
                        (const void *)(uintptr_t)buffer);
}

int fixture_read_sector(uint32_t lba, uint32_t buffer)
{
    return FM_SDHost_read_sector(&fixture_sd, lba,
                              (void *)(uintptr_t)buffer);
}

int fixture_write_sector(uint32_t lba, uint32_t buffer)
{
    return FM_SDHost_write_sector(&fixture_sd, lba,
                               (const void *)(uintptr_t)buffer);
}

void fixture_card_state(uint32_t buffer)
{
    volatile uint32_t *state = (volatile uint32_t *)(uintptr_t)buffer;
    state[0] = (uint32_t)(fixture_sd.initialized ? 1u : 0u) |
               (uint32_t)(fixture_sd.high_capacity ? 2u : 0u);
    state[1] = fixture_sd.rca;
    state[2] = fixture_sd.sector_count;
    state[3] = fixture_delays;
}

void fixture_host_state(uint32_t buffer)
{
    uint32_t state[6];
    volatile uint32_t *out = (volatile uint32_t *)(uintptr_t)buffer;
    uint32_t index;
    FM_SDHost_host_state(&fixture_sd, state);
    for (index = 0; index < 6; ++index)
        out[index] = state[index];
}

void fixture_command_status(uint32_t buffer)
{
    volatile uint32_t *state = (volatile uint32_t *)(uintptr_t)buffer;
    state[0] = fixture_sd.last_command;
    state[1] = fixture_sd.last_normal_status;
    state[2] = fixture_sd.last_error_status;
}

int fixture_fat_mount(void)
{
    int result = FM_SDHost_fatfs_device(&fixture_sd, &fixture_device);
    if (result == FM_SD_OK)
        result = x70_fatfs_mount(&fixture_fs, &fixture_device);
    return result;
}

int fixture_fat_unmount(void)
{
    x70_fatfs_unmount(&fixture_fs);
    return 0;
}

int fixture_fat_read(uint32_t path_address, uint32_t buffer,
                     uint32_t capacity)
{
    const char *path = (const char *)(uintptr_t)path_address;
    uint8_t *destination = (uint8_t *)(uintptr_t)buffer;
    uint32_t total = 0;
    FRESULT result;
    uint32_t bytes = 0;

    result = f_open(&fixture_file, path, FA_READ);
    if (result != FR_OK)
        return -(int)result;
    while (total < capacity) {
        result = (FRESULT)x70_fatfs_read(&fixture_file, destination + total,
                                         capacity - total, &bytes);
        if (result != FR_OK || bytes == 0)
            break;
        total += bytes;
    }
    if (f_close(&fixture_file) != FR_OK && result == FR_OK)
        result = FR_DISK_ERR;
    return result != FR_OK ? -(int)result : (int)total;
}

int fixture_fat_write(uint32_t path_address, uint32_t buffer,
                      uint32_t bytes)
{
    const char *path = (const char *)(uintptr_t)path_address;
    const uint8_t *source = (const uint8_t *)(uintptr_t)buffer;
    UINT written = 0;
    FRESULT result;

    result = f_open(&fixture_file, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (result == FR_OK)
        result = f_write(&fixture_file, source, bytes, &written);
    if (result == FR_OK && written != bytes)
        result = FR_DISK_ERR;
    if (result == FR_OK && f_sync(&fixture_file) != FR_OK)
        result = FR_DISK_ERR;
    if (f_close(&fixture_file) != FR_OK && result == FR_OK)
        result = FR_DISK_ERR;
    return result == FR_OK ? 0 : -(int)result;
}

/* Keep every entry point through the linker's section garbage collection. */
int fixture_fake_wait(uint32_t which, uint32_t base);

static void (*const fixture_entries[])(void) = {
    (void (*)(void))fixture_configure, (void (*)(void))fixture_initialize,
    (void (*)(void))fixture_read, (void (*)(void))fixture_write,
    (void (*)(void))fixture_read_sector, (void (*)(void))fixture_write_sector,
    (void (*)(void))fixture_high_speed, (void (*)(void))fixture_resume,
    (void (*)(void))fixture_card_state, (void (*)(void))fixture_host_state,
    (void (*)(void))fixture_command_status, (void (*)(void))fixture_fake_wait,
    (void (*)(void))fixture_fat_mount, (void (*)(void))fixture_fat_unmount,
    (void (*)(void))fixture_fat_read, (void (*)(void))fixture_fat_write,
    (void (*)(void))fixture_adopt, (void (*)(void))fixture_read_observed,
};

void fixture_retain(void)
{
    __asm__ __volatile__("" : : "r"(fixture_entries) : "memory");
}

FM_ON(FM_BootSettings, fixture_retain);

/* A RAM-backed register fixture for bounded timeout checks. The delay and
 * progress callbacks act as explicit external controller inputs; no emulator
 * device model or firmware instruction address is changed. */
#include "fm_sd_controller.h"
#include "../../../../../../firmware/exr-processor/boot/sd_progress.h"
static volatile uint8_t *fake_host;
static uint32_t fake_wait;

static void fixture_fake_delay(void *context, uint32_t units)
{
    volatile uint16_t *reset = (volatile uint16_t *)(fake_host + FM_SD_TIMEOUT_RESET);
    volatile uint16_t *clock = (volatile uint16_t *)(fake_host + FM_SD_CLOCK_CONTROL);
    (void)context;
    (void)units;
    if (fake_wait != 0)
        *reset = 0;
    if (fake_wait >= 3 && (fake_wait != 3 || (*clock & FM_SD_CLOCK_SD_ENABLE) == 0))
        *clock |= FM_SD_CLOCK_STABLE;
}

static void fixture_fake_progress(void *context, enum FM_SDHost_progress_point point,
                                  uint8_t command, uint16_t normal, uint32_t value)
{
    fm_sd_progress_driver(context, point, command, normal, value);
    if (fake_wait < 4 || point != FM_SD_PROGRESS_COMMAND_WAIT || normal || value)
        return;
    /* Complete ordinary commands; in case 5 leave CMD8 pending. */
    *(volatile uint16_t *)(fake_host + FM_SD_NORMAL_STATUS) =
        (uint16_t)((fake_wait == 5 && command == 8) ? 0 : 1);
    *(volatile uint16_t *)(fake_host + FM_SD_ERROR_STATUS) = 0;
    *(volatile uint16_t *)(fake_host + FM_SD_RESPONSE) =
        (uint16_t)(command == 8 ? 0x1aa : command == 41 ? 0x8000 : 0);
    *(volatile uint16_t *)(fake_host + FM_SD_RESPONSE + 2) = 0;
}

int fixture_fake_wait(uint32_t which, uint32_t base)
{
    int result;
    fake_wait = which;
    fake_host = (volatile uint8_t *)(uintptr_t)base;
    result = FM_SDHost_configure(&fixture_sd, base, 0x440, 0x500, 4, fixture_fake_delay, 0);
    if (result != FM_SD_OK)
        return result;
    fixture_sd.progress = fixture_fake_progress;
    *(volatile uint32_t *)(fake_host + FM_SD_PRESENT_STATE) =
        (1u << 16) | (which == 1 ? 3u : 0u);
    if (which <= 1)
        return FM_SDHost_host_reset(&fixture_sd);
    if (which <= 3)
        return FM_SDHost_host_clock(&fixture_sd, 0x440);
    return FM_SDHost_initialize(&fixture_sd);
}
