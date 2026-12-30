#include "rom_file.h"

#include "fm_boot_patch.h"
#include "fm_word_access.h"
#include "rom_bindings.generated.h"

#ifdef XPP_SD_BOOT_V2_FAST_SD
#include "fast_sd.h"
#endif

#define ROM_DRIVE 0u
#define ROM_PATCH_FILE_SIZE_OFFSET 0x10u
#define ROM_PATCH_CRC_OFFSET 0x14u
/* The existing Agate reader loads the opened file's size from object + 0x20. */
#define ROM_FILESYSTEM_FILE_SIZE_OFFSET 0x20u

static enum xpp_rom_file_result read_exact(uint8_t *destination, uint32_t length)
{
    uint32_t offset = 0;
    while (offset < length) {
        uint32_t remaining = length - offset;
        uint32_t request = remaining > XPP_ROM_FILE_CHUNK_SIZE
                               ? XPP_ROM_FILE_CHUNK_SIZE : remaining;
        uint16_t actual = 0;
        int32_t status = XPP_ROM_READ(ROM_DRIVE, destination + offset,
                                      request, &actual);
        if (status != 0)
            return XPP_ROM_FILE_ERROR_READ;
        if ((uint32_t)actual != request)
            return XPP_ROM_FILE_ERROR_SHORT_READ;
        offset += actual;
    }
    return XPP_ROM_FILE_OK;
}

#ifdef XPP_SD_BOOT_V2_FAST_SD
/* Agate read at 0xfff028e8..0xfff029dc follows the FAT at each
 * cluster boundary. The byte index is for the next sector; the
 * LBA is for the last sector read. Keep both and the offset in sync. */
#define ROM_CLUSTER_SECTORS 0x01u
#define ROM_NEXT_CLUSTER_SECTOR 0x03u
#define ROM_FILE_OFFSET 0x1cu
#define ROM_LAST_SECTOR 0x2cu

static enum xpp_rom_file_result read_bounced(uint8_t *destination, uint32_t length)
{
    uint8_t sector[XPP_FAST_SD_SECTOR_SIZE];
    while (length != 0) {
        uint32_t size = length < XPP_FAST_SD_SECTOR_SIZE ? length : XPP_FAST_SD_SECTOR_SIZE;
        enum xpp_rom_file_result result = read_exact(sector, size);
        if (result != XPP_ROM_FILE_OK)
            return result;
        for (uint32_t i = 0; i < size; ++i)
            destination[i] = sector[i];
        destination += size;
        length -= size;
    }
    return XPP_ROM_FILE_OK;
}

static enum xpp_rom_file_result read_with_bursts(uint8_t *filesystem,
                                              uint8_t *destination, uint32_t length)
{
    uint32_t offset = 0;
    if ((uintptr_t)destination % XPP_FAST_SD_SECTOR_SIZE != 0)
        return read_bounced(destination, length);
    while (length - offset >= XPP_FAST_SD_SECTOR_SIZE) {
        enum xpp_rom_file_result result = read_exact(destination + offset, XPP_FAST_SD_SECTOR_SIZE);
        if (result != XPP_ROM_FILE_OK)
            return result;
        uint32_t next = filesystem[ROM_NEXT_CLUSTER_SECTOR];
        uint32_t cluster_sectors = filesystem[ROM_CLUSTER_SECTORS];
        uint32_t last = FM_readLe32(filesystem + ROM_LAST_SECTOR);
        uint32_t count = (length - offset) / XPP_FAST_SD_SECTOR_SIZE - 1;
        uint32_t boundary_sectors;
        offset += XPP_FAST_SD_SECTOR_SIZE;
        if (next == 0 || next > cluster_sectors || cluster_sectors > 128 ||
                FM_readLe32(filesystem + ROM_FILE_OFFSET) != offset)
            break;
        if (count > cluster_sectors - next)
            count = cluster_sectors - next;
        boundary_sectors = (XPP_FAST_SD_BOUNDARY - ((uintptr_t)(destination + offset)
                            % XPP_FAST_SD_BOUNDARY)) / XPP_FAST_SD_SECTOR_SIZE;
        if (count > boundary_sectors)
            count = boundary_sectors;
        if (count < 2)
            continue;
        if (last > UINT32_MAX - count ||
                !xpp_fast_sd_read(last + 1, count, destination + offset))
            break;
        offset += count * XPP_FAST_SD_SECTOR_SIZE;
        filesystem[ROM_NEXT_CLUSTER_SECTOR] = (uint8_t)(next + count);
        FM_writeLe32(filesystem + ROM_FILE_OFFSET, offset);
        FM_writeLe32(filesystem + ROM_LAST_SECTOR, last + count);
    }
    /* ROM routes SRAM destinations through its byte-exact bounce path.
     * Keep its DRAM DMA requests whole-sector, including after a fallback. */
    uint32_t whole = (length - offset) & ~(XPP_FAST_SD_SECTOR_SIZE - 1u);
    enum xpp_rom_file_result result = read_exact(destination + offset, whole);
    offset += whole;
    return result == XPP_ROM_FILE_OK ? read_bounced(destination + offset, length - offset)
                                     : result;
}
#endif

enum xpp_rom_file_result xpp_rom_file_read_patch(const char *name, uint8_t *destination,
                                uint32_t capacity, uint32_t *length)
{
    uint8_t *filesystem = (uint8_t *)(uintptr_t)XPP_ROM_FILESYSTEM;
    uint32_t file_size;
    int32_t status;

    if (!name || !destination || !length || capacity < XPP_ROM_FILE_HEADER_SIZE)
        return XPP_ROM_FILE_ERROR_ARGUMENT;
    *length = 0;
    status = XPP_ROM_MOUNT(ROM_DRIVE, filesystem);
    if (status != 0)
        return XPP_ROM_FILE_ERROR_MOUNT;
    status = XPP_ROM_OPEN(ROM_DRIVE, name);
    if (status != 0)
        return XPP_ROM_FILE_MISSING;

    file_size = FM_readLe32(filesystem + ROM_FILESYSTEM_FILE_SIZE_OFFSET);
    if (file_size < XPP_ROM_FILE_HEADER_SIZE)
        return XPP_ROM_FILE_ERROR_FORMAT;
    if (file_size > capacity)
        return XPP_ROM_FILE_ERROR_OVERSIZED;

#ifdef XPP_SD_BOOT_V2_FAST_SD
    status = read_with_bursts(filesystem, destination, file_size);
#else
    status = read_exact(destination, file_size);
#endif
    if (status == XPP_ROM_FILE_OK)
        *length = file_size;
    return status;
}

static int patch_file_size_matches(const uint8_t *data, uint32_t length)
{
    return length >= XPP_ROM_FILE_HEADER_SIZE &&
           FM_readLe32(data + ROM_PATCH_FILE_SIZE_OFFSET) == length;
}

static enum xpp_rom_file_result complete_patch_crc(const uint8_t *data, uint32_t length,
                                                   struct fm_boot_patch_crc *crc)
{
    fm_boot_patch_crc_feed(crc, data + crc->length, length - crc->length);
    if ((crc->value ^ 0xFFFFFFFFu) != FM_readLe32(data + ROM_PATCH_CRC_OFFSET))
        return XPP_ROM_FILE_ERROR_CRC;
    return XPP_ROM_FILE_OK;
}

enum xpp_rom_file_result xpp_rom_file_validate_patch(const uint8_t *data, uint32_t length,
                                struct fm_boot_patch_crc *crc)
{
    if (!patch_file_size_matches(data, length))
        return XPP_ROM_FILE_ERROR_FORMAT;
    fm_boot_patch_crc_start(crc);
    return complete_patch_crc(data, length, crc);
}

enum xpp_rom_file_result xpp_rom_file_finish_patch_crc(const uint8_t *data, uint32_t length,
                                struct fm_boot_patch_crc *crc)
{
    if (crc->length > length || !patch_file_size_matches(data, length))
        return XPP_ROM_FILE_ERROR_FORMAT;
    return complete_patch_crc(data, length, crc);
}
