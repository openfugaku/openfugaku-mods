#ifndef XPP_SD_BOOT_V2_ROM_FILE_H
#define XPP_SD_BOOT_V2_ROM_FILE_H

#include <stdint.h>
#include "fm_boot_patch.h"

enum xpp_rom_file_result {
    XPP_ROM_FILE_OK = 0,
    XPP_ROM_FILE_MISSING = 1,
    XPP_ROM_FILE_ERROR_ARGUMENT = -1,
    XPP_ROM_FILE_ERROR_MOUNT = -2,
    XPP_ROM_FILE_ERROR_READ = -3,
    XPP_ROM_FILE_ERROR_SHORT_READ = -4,
    XPP_ROM_FILE_ERROR_OVERSIZED = -5,
    XPP_ROM_FILE_ERROR_CRC = -6,
    XPP_ROM_FILE_ERROR_FORMAT = -7
};

#define XPP_ROM_FILE_CHUNK_SIZE 0x8000u
#define XPP_ROM_FILE_HEADER_SIZE FM_BOOT_PATCH_HEADER_SIZE

/* Read one complete FMBPATCH root file. `capacity` is the caller's maximum;
 * on success, `length` is the exact on-disk file size. Destination bytes are
 * staging only: validate them before passing them to fm_boot_patch_parse.
 * Mount/open mutate the ROM filesystem object. Calls must be serialized;
 * the caller must allow the ROM to own that object throughout this read. */
enum xpp_rom_file_result xpp_rom_file_read_patch(const char *name, uint8_t *destination,
                                uint32_t capacity, uint32_t *length);
enum xpp_rom_file_result xpp_rom_file_validate_patch(const uint8_t *data, uint32_t length,
                                struct fm_boot_patch_crc *crc);
/* Checks the header and completes a CRC started during the read. */
enum xpp_rom_file_result xpp_rom_file_finish_patch_crc(const uint8_t *data, uint32_t length,
                                struct fm_boot_patch_crc *crc);

#endif
