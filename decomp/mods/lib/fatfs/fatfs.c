/* Mount and extent helpers around the pinned FatFs core. */
#include "x70_fatfs.h"
#include "diskio.h"

void x70_fatfs_bind(const struct x70_fatfs_block_device *device);

int x70_fatfs_mount(struct x70_fatfs *file_system,
                    const struct x70_fatfs_block_device *device)
{
    FRESULT result;
    if (!file_system || !device || !device->read || !device->sector_count)
        return FR_INVALID_PARAMETER;
    file_system->device = device;
    x70_fatfs_bind(device);
    result = f_mount(&file_system->volume, "", 1);
#ifdef X70_FATFS_EXFAT
    if (result == FR_OK && file_system->volume.fs_type != FS_FAT32
            && file_system->volume.fs_type != FS_EXFAT) {
#else
    if (result == FR_OK && file_system->volume.fs_type != FS_FAT32) {
#endif
        x70_fatfs_unmount(file_system);
        return FR_NO_FILESYSTEM;
    }
    return result;
}

void x70_fatfs_unmount(struct x70_fatfs *file_system)
{
    if (!file_system) return;
    (void)f_mount(0, "", 0);
    file_system->device = 0;
    x70_fatfs_bind(0);
}

int x70_fatfs_next_extent(FIL *file, uint32_t max_sectors,
                          uint32_t *lba, uint32_t *sectors)
{
    FATFS *volume;
#ifdef X70_FATFS_EXFAT
    uint64_t remaining, position, bytes;
    uint32_t cluster_bytes, cluster_sectors, offset;
    uint32_t count, wanted, cluster_offset;
#else
    uint32_t cluster_bytes, cluster_sectors, offset, remaining, position;
    uint32_t count, wanted, bytes, cluster_offset;
#endif
    uint64_t data_lba;
    DWORD cluster, first;
    FRESULT result;

    if (!file || !lba || !sectors || !max_sectors || file->obj.fs == 0)
        return FR_INVALID_PARAMETER;
    *sectors = 0;
    if (file->fptr >= file->obj.objsize) return FR_OK;
    if (file->fptr % 512) return FR_INVALID_PARAMETER;
#ifdef X70_FATFS_EXFAT
    position = file->fptr;
#else
    position = (uint32_t)file->fptr;
#endif
    volume = file->obj.fs;
    if (!volume->csize || volume->database < volume->volbase)
        return FR_INVALID_PARAMETER;

    if (file->fptr) {
        /* f_lseek(offset) keeps the preceding cluster at an exact cluster
         * boundary, so seek one byte into the run to identify its cluster. */
        result = f_lseek(file, position + 1);
        if (result != FR_OK) return (int)result;
        cluster = file->clust;
        result = f_lseek(file, position);
        if (result != FR_OK) return (int)result;
    } else {
        cluster = file->obj.sclust;
    }
    if (cluster < 2 || cluster >= volume->n_fatent) return FR_INT_ERR;

    cluster_sectors = volume->csize;
    cluster_bytes = cluster_sectors * 512u;
#ifdef X70_FATFS_EXFAT
    offset = (uint32_t)(position % cluster_bytes);
    remaining = file->obj.objsize - position;
    {
        uint64_t wanted64 = (remaining + 511u) / 512u;
        wanted = wanted64 > max_sectors ? max_sectors : (uint32_t)wanted64;
    }
#else
    offset = position % cluster_bytes;
    remaining = (uint32_t)(file->obj.objsize - position);
    wanted = (remaining + 511u) / 512u;
    if (wanted > max_sectors) wanted = max_sectors;
#endif
    cluster_offset = offset / 512u;
    count = cluster_sectors - cluster_offset;
    first = cluster;
    /* Each further cluster joins the run when the chain moves to the next
     * cluster on the volume; seeking one byte into it follows the chain. */
    while (count < wanted) {
#ifdef X70_FATFS_EXFAT
        result = f_lseek(file, position + (uint64_t)count * 512u + 1u);
#else
        result = f_lseek(file, position + count * 512u + 1u);
#endif
        if (result != FR_OK) return (int)result;
        if (file->clust != cluster + 1u) break;
        cluster = file->clust;
        count += cluster_sectors;
    }
    if (count > wanted) count = wanted;
#ifdef X70_FATFS_EXFAT
    bytes = (uint64_t)count * 512u;
#else
    bytes = count * 512u;
#endif
    if (bytes > remaining) bytes = remaining;
    data_lba = (uint64_t)volume->database
        + (uint64_t)(first - 2) * cluster_sectors + cluster_offset;
    if (data_lba > 0xffffffffu) return FR_INT_ERR;
    *lba = (uint32_t)data_lba;
    result = f_lseek(file, position + bytes);
    if (result != FR_OK) return (int)result;
#ifdef X70_FATFS_EXFAT
    *sectors = (uint32_t)((bytes + 511u) / 512u);
#else
    *sectors = (bytes + 511u) / 512u;
#endif
    return FR_OK;
}

int x70_fatfs_read(FIL *file, void *buffer, uint32_t length,
                   uint32_t *received)
{
    uint8_t *bytes = buffer;
    uint32_t done = 0;
    FRESULT result;

    if (!file || !received || (!buffer && length)) return FR_INVALID_PARAMETER;
    *received = 0;
    while (done < length && file->fptr < file->obj.objsize) {
        uint32_t whole = (length - done) / 512u;
#ifdef X70_FATFS_EXFAT
        uint64_t left = (file->obj.objsize - file->fptr) / 512u;
        UINT count = 0;
        if ((uint64_t)whole > left) whole = (uint32_t)left;
#else
        uint32_t left = (uint32_t)((file->obj.objsize - file->fptr) / 512u);
        UINT count = 0;
        if (whole > left) whole = left;
#endif
        /* A writer's sector buffer can hold data newer than the card. */
        if (whole && file->fptr % 512u == 0 && !(file->flag & FA_WRITE)) {
            uint32_t lba, sectors;
            result = (FRESULT)x70_fatfs_next_extent(file, whole, &lba, &sectors);
            if (result != FR_OK) return (int)result;
            if (!sectors) break;
            if (disk_read(file->obj.fs->pdrv, bytes + done, lba, sectors) != RES_OK)
                return FR_DISK_ERR;
            done += sectors * 512u;
            continue;
        }
        /* Up to the next sector boundary, then whole sectors again. */
        if (whole && file->fptr % 512u && !(file->flag & FA_WRITE)) {
            uint32_t head = 512u - (uint32_t)(file->fptr % 512u);
            result = f_read(file, bytes + done,
                            length - done < head ? length - done : head, &count);
        } else {
            result = f_read(file, bytes + done, length - done, &count);
        }
        if (result != FR_OK) return (int)result;
        if (!count) break;
        done += count;
    }
    *received = done;
    return FR_OK;
}
