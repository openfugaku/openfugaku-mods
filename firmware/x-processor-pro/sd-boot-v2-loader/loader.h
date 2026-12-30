#ifndef XPP_SD_BOOT_V2_LOADER_H
#define XPP_SD_BOOT_V2_LOADER_H
#include "fm_boot_patch.h"

/* Validate the complete format and fixed-loader contract before any install.
 * There is no firmware RAM to compare until the three later triggers. */
int32_t xpp_sd_boot_v2_install(const void *file, uint32_t length,
                              const struct fm_boot_patch_crc *crc,
                              uint32_t *apply_entry);
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
struct v2_body_record;
int32_t xpp_sd_boot_v2_install_shared(const struct v2_body_record *record,
                                      const void *file, uint32_t length,
                                      const struct fm_boot_patch_crc *crc,
                                      uint32_t *apply_entry);
#endif
#endif
