/* FatFs single block-device adapter for the boot SD host. */
#ifndef FM_SD_FATFS_H
#define FM_SD_FATFS_H

#include "fm_sd_host.h"
#include "x70_fatfs.h"

/* Both adapters need an initialized host with known capacity. The host and
 * caller-owned device must outlive the mounted volume. */
int FM_SDHost_fatfs_device(struct FM_SDHost *sd,
                           struct x70_fatfs_block_device *device);

/* A loader that adopts the ROM's powered SD card never cold-starts it.
 * FatFs checks status on mount without linking identification and reset. */
int FM_SDHost_adopted_device(struct FM_SDHost *sd,
                             struct x70_fatfs_block_device *device);

#endif
