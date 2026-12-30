/* FatFs block-device callbacks over the boot SD host. */
#include "fm_sd_fatfs.h"

static int FM_SDHost_fat_initialize(void *context)
{
    struct FM_SDHost *sd = context;
    /* FatFs initializes the volume on every mount; a card this driver has
     * already brought up needs no second identification. */
    if (sd != 0 && sd->initialized)
        return 0;
    return FM_SDHost_initialize(sd) == FM_SD_OK ? 0 : -1;
}

static int FM_SDHost_fat_status(void *context)
{
    struct FM_SDHost *sd = context;
    return sd != 0 && sd->initialized ? 0 : -1;
}

static int FM_SDHost_fat_read(void *context, uint32_t lba, uint32_t sectors,
                           void *data)
{
    return FM_SDHost_read((struct FM_SDHost *)context, lba, sectors, data) ==
           FM_SD_OK ? 0 : -1;
}

static int FM_SDHost_fat_write(void *context, uint32_t lba, uint32_t sectors,
                            const void *data)
{
    return FM_SDHost_write((struct FM_SDHost *)context, lba, sectors, data) ==
           FM_SD_OK ? 0 : -1;
}

int FM_SDHost_adopted_device(struct FM_SDHost *sd,
                        struct x70_fatfs_block_device *device)
{
    if (sd == 0 || device == 0 || !sd->initialized || sd->sector_count == 0)
        return FM_SD_INVALID_ARGUMENT;
    device->context = sd;
    device->sector_count = sd->sector_count;
    device->initialize = 0;
    device->status = FM_SDHost_fat_status;
    device->read = FM_SDHost_fat_read;
    device->write = FM_SDHost_fat_write;
    device->sync = 0;
    return FM_SD_OK;
}

int FM_SDHost_fatfs_device(struct FM_SDHost *sd,
                           struct x70_fatfs_block_device *device)
{
    int result = FM_SDHost_adopted_device(sd, device);
    if (result == FM_SD_OK)
        device->initialize = FM_SDHost_fat_initialize;
    return result;
}
