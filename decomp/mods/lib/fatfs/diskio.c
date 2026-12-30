/* Low-level FatFs disk interface over x70_fatfs_block_device. */
#include "x70_fatfs.h"
#include "diskio.h"

static const struct x70_fatfs_block_device *device;

void x70_fatfs_bind(const struct x70_fatfs_block_device *next);

void x70_fatfs_bind(const struct x70_fatfs_block_device *next)
{
    device = next;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv || !device) return STA_NOINIT;
    if (device->status && device->status(device->context)) return STA_NOINIT;
    return 0;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv || !device) return STA_NOINIT;
    if (device->initialize && device->initialize(device->context))
        return STA_NOINIT;
    return disk_status(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buffer, LBA_t sector, UINT count)
{
    if (pdrv || !device || !device->read) return RES_NOTRDY;
    if (!buffer || !count || sector > device->sector_count
            || count > device->sector_count - sector)
        return RES_PARERR;
    return device->read(device->context, (uint32_t)sector, (uint32_t)count,
                        buffer) ? RES_ERROR : RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buffer, LBA_t sector, UINT count)
{
    if (pdrv || !device || !device->write) return RES_WRPRT;
    if (!buffer || !count || sector > device->sector_count
            || count > device->sector_count - sector)
        return RES_PARERR;
    return device->write(device->context, (uint32_t)sector, (uint32_t)count,
                         buffer) ? RES_ERROR : RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE command, void *buffer)
{
    if (pdrv || !device) return RES_NOTRDY;
    switch (command) {
    case CTRL_SYNC:
        return device->sync && device->sync(device->context)
            ? RES_ERROR : RES_OK;
    case GET_SECTOR_COUNT:
        if (!buffer) return RES_PARERR;
        *(DWORD *)buffer = device->sector_count;
        return RES_OK;
    case GET_SECTOR_SIZE:
        if (!buffer) return RES_PARERR;
        *(WORD *)buffer = 512;
        return RES_OK;
    case GET_BLOCK_SIZE:
        if (!buffer) return RES_PARERR;
        *(DWORD *)buffer = 1;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}
