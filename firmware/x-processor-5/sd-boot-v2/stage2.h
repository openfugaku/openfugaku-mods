/* Common XP5 release selection on an initialized SD card. */
#ifndef FM_XP5_STAGE2_H
#define FM_XP5_STAGE2_H

#include "x70_fatfs.h"
#include "x70_ota_store.h"

struct FM_XP5_Selection {
    struct x70_ota_boot_plan plan;
    /* Valid until the next selection. A chain request has no manifest. */
    const struct x70_ota_manifest *manifest;
    unsigned int bytes;
};

/* The caller identifies the firmware, owns the load area and handles any
 * cache or control transfer. A negative result never authorizes a transfer. */
int FM_XP5_select(const struct x70_fatfs_block_device *device, const char *firmware,
                  const struct x70_ota_last_boot *boot, int chained,
                  void *destination, unsigned int capacity, struct FM_XP5_Selection *out);

#endif
