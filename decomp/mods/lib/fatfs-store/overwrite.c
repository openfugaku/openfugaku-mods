/* In-place rewrite of a one-sector file. Kept out of store.c, which stage 2
 * compiles and must keep compiling to the same bytes. */
#include "x70_fatfs_store_overwrite.h"

#include <string.h>

int x70_fatfs_store_overwrite(struct x70_fatfs_store *store, const char *path,
                              const void *data, unsigned int length,
                              void *sector)
{
    const struct x70_fatfs_block_device *device;
    struct x70_fatfs_store_file *entry = 0;
    uint32_t lba = 0, sectors = 0;
    unsigned int index;
    FRESULT result;
    int mapped;
    if (!store || !store->volume || !(device = store->volume->device) ||
        !device->write || !path || !data || !sector || !length)
        return X70_OTA_ERROR_IO;
    for (index = 0; index < X70_FATFS_STORE_HANDLES && !entry; ++index)
        if (!store->files[index].used) entry = &store->files[index];
    if (!entry) return X70_OTA_ERROR_IO;
    result = f_open(&entry->file, path, FA_READ);
    if (result == FR_NO_FILE || result == FR_NO_PATH) return X70_OTA_ERROR_MISSING;
    if (result != FR_OK) return X70_OTA_ERROR_IO;
    if (f_size(&entry->file) != length || length > 512u) {
        (void)f_close(&entry->file);
        return X70_OTA_ERROR_SIZE;
    }
    mapped = x70_fatfs_next_extent(&entry->file, 1, &lba, &sectors);
    (void)f_close(&entry->file);
    if (mapped != FR_OK || sectors != 1u) return X70_OTA_ERROR_IO;
    memset(sector, 0, 512u);
    memcpy(sector, data, length);
    if (device->write(device->context, lba, 1, sector)) return X70_OTA_ERROR_IO;
    if (device->sync && device->sync(device->context)) return X70_OTA_ERROR_IO;
    return 0;
}
