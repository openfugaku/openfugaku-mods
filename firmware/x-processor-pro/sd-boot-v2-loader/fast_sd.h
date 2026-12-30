#ifndef XPP_SD_BOOT_V2_FAST_SD_H
#define XPP_SD_BOOT_V2_FAST_SD_H

#include <stdint.h>

#define XPP_FAST_SD_SECTOR_SIZE 512u
#define XPP_FAST_SD_BOUNDARY_SELECT 7u
#define XPP_FAST_SD_BOUNDARY (4096u << XPP_FAST_SD_BOUNDARY_SELECT)

/* Called only between Agate ROM file reads, with interrupts and D-cache off.
 * Returns 1 on success and 0 when the ROM can retry from the same cursor.
 * A controller or SD card that cannot be restored prevents handoff. */
int xpp_fast_sd_read(uint32_t sector, uint32_t count, uint8_t *destination);

#endif
