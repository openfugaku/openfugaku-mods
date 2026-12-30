/* In-place rewrite of a one-sector file on a FatFs volume.
 *
 * Declared apart from x70_fatfs_store.h: stage 2 includes that header and
 * must keep compiling to the same bytes (see fm_boot_timeline.h on how a
 * new declaration reorders its BSS). Stage 3 includes this one. */
#ifndef X70_FATFS_STORE_OVERWRITE_H
#define X70_FATFS_STORE_OVERWRITE_H

#include "x70_fatfs_store.h"

/* Write a file's new content over it in place, as one device write of its
 * first sector. The file must exist with exactly `length` bytes, at most one
 * sector: X70_OTA_ERROR_MISSING or X70_OTA_ERROR_SIZE otherwise, and nothing
 * is written. No cluster is allocated and no FAT or directory sector is
 * written, so the cost does not grow with the volume's used space (creating
 * a file searches the FAT from its start for a free cluster), and a power
 * cut leaves the old sector or the new one. `sector` is 512 bytes of
 * caller-owned scratch, aligned as the block device requires. */
int x70_fatfs_store_overwrite(struct x70_fatfs_store *store, const char *path,
                              const void *data, unsigned int length,
                              void *sector);

#endif
