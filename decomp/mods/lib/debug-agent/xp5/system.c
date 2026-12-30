#include <string.h>

#include "../include/fm_debug_platform.h"
#include "stock.h"

#define WORKER_PRIORITY 10u
#define FIRST_CORE 1u
#define POWER_OFF_REQUEST 0x87u
#define WAKE_UP_START 0x20u

uint32_t FM_DebugPlatform_ticks(void)
{
    uint32_t tick = 0;
    kernel_get_tick(&tick);
    return tick;
}

uint64_t FM_DebugPlatform_counter(void)
{
    uint64_t value;
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(value));
    return value;
}

uint32_t FM_DebugPlatform_clock(void)
{
    struct {
        uint16_t year;
        uint8_t month, day, hour, minute, second, pad;
    } calendar;
    uint8_t now[6] = {0};

    (void)calendar_read(now);
    calendar.year = (uint16_t)(2000u + now[0]);
    calendar.month = now[1];
    calendar.day = now[2];
    calendar.hour = now[3];
    calendar.minute = now[4];
    calendar.second = now[5];
    calendar.pad = 0;
    return calendar_seconds(&calendar);
}

void FM_DebugPlatform_sleep(uint32_t milliseconds)
{
    (void)task_sleep(milliseconds);
}

int FM_DebugPlatform_startWorker(void (*entry)(void), void *stack, uint32_t bytes)
{
    const StockTask task = {entry, WORKER_PRIORITY, 0, bytes, stack, 2, "fm_debug"};
    /* As stock does for its own Linux tasks: created stopped, placed on the
     * first core, then started. Started at once, it never ran. */
    const int32_t id = task_create(0, 0, &task);
    if (id <= 0)
        return -1;
    return task_affinity(id, FIRST_CORE) != 0 || task_start((uint32_t)id) != 0;
}

void FM_DebugPlatform_keepAwake(void)
{
    if (auto_power_off_timer)
        auto_power_off_restart();
}

/* Files ----------------------------------------------------------------------- */

/* As the SD card loader does on both sides of a read: no dirty line is written back
 * over the file's bytes, and the CPU sees them however they came. */
static void flush_data(uint64_t address, uint64_t bytes)
{
    uint64_t control;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(control));
    const uint64_t line = 4ul << (control >> 16 & 15u);

    for (uint64_t at = address & ~(line - 1u); at < address + bytes; at += line)
        __asm__ volatile("dc civac, %0" : : "r"(at) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}

#define FILE_NOT_FOUND 0xbu

/* FM_DEBUG_FILE_OK and the file's size, or why not. */
static int file_size(const char *path, uint32_t *size)
{
    uint8_t information[0x40] __attribute__((aligned(8)));
    const uint32_t status = (uint32_t)file_get_information(path, 0, information);

    memcpy(size, information, sizeof(*size));
    if (status)
        return status == FILE_NOT_FOUND ? FM_DEBUG_FILE_MISSING : FM_DEBUG_FILE_ERROR;
    return FM_DEBUG_FILE_OK;
}

int FM_DebugPlatform_fileRead(const char *path, uint32_t offset, void *buffer, uint32_t bytes, uint32_t *count)
{
    uint32_t handle = 0, size = 0;
    int status = file_size(path, &size);

    *count = 0;
    if (status != FM_DEBUG_FILE_OK)
        return status;
    if (offset >= size || !bytes)
        return FM_DEBUG_FILE_OK;
    if (bytes > size - offset)
        bytes = size - offset;
    if (file_open(path, 0, 0, &handle) != 0)
        return FM_DEBUG_FILE_ERROR;
    flush_data((uint64_t)buffer, bytes);
    if ((offset && file_seek(handle, offset, 0, 0) != 0) || file_read(buffer, bytes, handle, 0, count) != 0 ||
        *count != bytes)
        status = FM_DEBUG_FILE_ERROR;
    flush_data((uint64_t)buffer, bytes);
    if (file_close(handle, 0) != 0)
        status = FM_DEBUG_FILE_ERROR;
    return status;
}

int FM_DebugPlatform_fileWrite(const char *path, const void *buffer, uint32_t bytes)
{
    return file_write_whole(path, buffer, bytes, 0, 0) == 0 ? FM_DEBUG_FILE_OK : FM_DEBUG_FILE_ERROR;
}

int FM_DebugPlatform_fileDelete(const char *path)
{
    uint32_t size;
    const int status = file_size(path, &size);
    if (status != FM_DEBUG_FILE_OK)
        return status;
    return file_delete(path) == 0 ? FM_DEBUG_FILE_OK : FM_DEBUG_FILE_ERROR;
}

/* Restart ------------------------------------------------------------------------ */

int FM_DebugPlatform_restart(uint32_t seconds)
{
    const uint32_t request[3] = {POWER_OFF_REQUEST, FM_DebugPlatform_clock() + seconds, 0};
    const uint32_t before = stock_boot_flags;
    int status;

    stock_boot_flags = before | WAKE_UP_START;
    status = power_off_send(request);
    if (status)
        stock_boot_flags = before;
    return status;
}
