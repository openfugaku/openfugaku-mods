/* FatFs on an injected single block device. */
#ifndef X70_FATFS_H
#define X70_FATFS_H

#include <stdint.h>
#include "ff.h"

struct x70_fatfs_block_device {
    void *context;
    uint32_t sector_count;
    int (*initialize)(void *context);
    int (*status)(void *context);
    int (*read)(void *context, uint32_t lba, uint32_t sectors, void *data);
    int (*write)(void *context, uint32_t lba, uint32_t sectors, const void *data);
    int (*sync)(void *context);
};

struct x70_fatfs {
    FATFS volume;
    const struct x70_fatfs_block_device *device;
};

/* FatFs has one logical volume and one physical drive. Callers serialize all
 * access to the mounted file system. A read is required; read-only devices
 * leave write clear. Every block callback returns zero on success. */
int x70_fatfs_mount(struct x70_fatfs *file_system,
                    const struct x70_fatfs_block_device *device);
void x70_fatfs_unmount(struct x70_fatfs *file_system);

/* Map the next contiguous sector run in an open file, across clusters that
 * follow each other on the volume, up to max_sectors. The file position is
 * advanced and must be sector aligned. */
int x70_fatfs_next_extent(FIL *file, uint32_t max_sectors,
                          uint32_t *lba, uint32_t *sectors);

/* f_read for a file opened read-only, reading its whole sectors with one
 * device read per contiguous run rather than one per cluster; partial
 * sectors and files opened for writing go through f_read. */
int x70_fatfs_read(FIL *file, void *buffer, uint32_t length,
                   uint32_t *received);

#endif
