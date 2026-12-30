#include "loader.h"
#include "fm_boot_patch_resident.h"
#include "fm_word_access.h"
#include "loader_bindings.generated.h"
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
#include "shared_loader.h"
#endif

#define CONTRACT_ERROR (-100)

static int fits(uint32_t address, uint32_t size, uint32_t base, uint32_t capacity)
{
    return address >= base && address - base <= capacity &&
           size <= capacity - (address - base);
}

#ifndef XPP_SD_BOOT_V2_SHARED_LOADER
static int immediate_ok(uint32_t address, uint32_t size)
{
    unsigned int i;
    for (i = 0; i < sizeof(v2_immediate_ranges) / sizeof(v2_immediate_ranges[0]); ++i)
        if (fits(address, size, v2_immediate_ranges[i][0], v2_immediate_ranges[i][1]))
            return 1;
    return 0;
}

static int group_run_ok(uint32_t group, const uint8_t *run)
{
    uint32_t address = FM_readLe32(run), size = FM_readLe32(run + 4);
    uint32_t flags = FM_readLe32(run + 16);
    unsigned int i;
    if (!size || (flags & ~3u) || address > 0xffffffffu - size)
        return 0;
    if ((address < V2_HOOK6_SITE + 4u && V2_HOOK6_SITE < address + size) ||
        (address < V2_HOOK7_SITE + 4u && V2_HOOK7_SITE < address + size))
        return 0;
    for (i = 0; i < sizeof(v2_group_ranges) / sizeof(v2_group_ranges[0]); ++i)
        if (v2_group_ranges[i][0] == group &&
            fits(address, size, v2_group_ranges[i][1], v2_group_ranges[i][2]))
            return 1;
    return 0;
}

int32_t xpp_sd_boot_v2_install(const void *file, uint32_t length,
                              const struct fm_boot_patch_crc *crc,
                              uint32_t *apply_entry)
{
    struct fm_boot_patch patch;
    const uint8_t *resident;
    uint32_t i, group;
    int32_t status;
    if (!apply_entry)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    *apply_entry = 0;
    status = fm_boot_patch_parse(file, length, V2_FIRMWARE_ID, crc, &patch);
    if (status != FM_BOOT_PATCH_OK)
        return status;
    if (length > V2_CAPACITY || patch.check_count || patch.boot_files_size ||
        patch.resident_address != V2_RESIDENT || patch.resident_size > V2_RESIDENT_SIZE ||
        patch.group_count != 3u)
        return CONTRACT_ERROR;
    for (i = 0; i < patch.immediate_count; ++i) {
        const uint8_t *run = patch.file + patch.immediate_offset + i * 20u;
        if (!immediate_ok(FM_readLe32(run), FM_readLe32(run + 4)) ||
            (FM_readLe32(run + 16) & ~13u))
            return CONTRACT_ERROR;
    }
    resident = patch.file + patch.resident_offset;
    for (group = 0; group < 3u; ++group) {
        const uint8_t *table = resident + FM_readLe32(resident + 8) + group * 12u;
        uint32_t first = FM_readLe32(table), count = FM_readLe32(table + 4);
        if (FM_readLe32(table + 8) != v2_trigger_sites[group])
            return CONTRACT_ERROR; /* A zero site would auto-apply a future group. */
        for (i = 0; i < count; ++i)
            if (!group_run_ok(group, resident + FM_readLe32(resident + 12) + (first + i) * 20u))
                return CONTRACT_ERROR;
    }
    status = fm_boot_patch_install(&patch);
    if (status != FM_BOOT_PATCH_OK)
        return status;
    *apply_entry = patch.resident_address + FM_readLe32(resident + 0x18);
    return FM_BOOT_PATCH_OK;
}
#else
static int immediate_ok_record(const struct v2_body_record *record,
                               uint32_t address, uint32_t size)
{
    for (uint32_t i = 0; i < record->immediate_range_count; ++i)
        if (fits(address, size, record->immediate_ranges[i][0],
                 record->immediate_ranges[i][1]))
            return 1;
    return 0;
}

static int group_run_ok_record(const struct v2_body_record *record, uint32_t group,
                               const uint8_t *run)
{
    uint32_t address = FM_readLe32(run), size = FM_readLe32(run + 4);
    uint32_t flags = FM_readLe32(run + 16);
    if (!size || (flags & ~3u) || address > 0xffffffffu - size)
        return 0;
    if ((address < record->hook6_site + 4u && record->hook6_site < address + size) ||
        (address < record->hook7_site + 4u && record->hook7_site < address + size))
        return 0;
    for (uint32_t i = 0; i < record->group_range_count; ++i)
        if (record->group_ranges[i][0] == group &&
            fits(address, size, record->group_ranges[i][1], record->group_ranges[i][2]))
            return 1;
    return 0;
}

int32_t xpp_sd_boot_v2_install_shared(const struct v2_body_record *record,
                                      const void *file, uint32_t length,
                                      const struct fm_boot_patch_crc *crc,
                                      uint32_t *apply_entry)
{
    struct fm_boot_patch patch;
    const uint8_t *resident;
    int32_t status;
    if (!apply_entry || !record)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    *apply_entry = 0;
    status = fm_boot_patch_parse(file, length, record->firmware_id, crc, &patch);
    if (status != FM_BOOT_PATCH_OK)
        return status;
    if (length > record->staging_size || patch.check_count || patch.boot_files_size ||
        patch.resident_address != V2_RESIDENT || patch.resident_size > V2_RESIDENT_SIZE ||
        patch.group_count != record->trigger_count || patch.group_count != 3u)
        return CONTRACT_ERROR;
    for (uint32_t i = 0; i < patch.immediate_count; ++i) {
        const uint8_t *run = patch.file + patch.immediate_offset + i * 20u;
        if (!immediate_ok_record(record, FM_readLe32(run), FM_readLe32(run + 4)) ||
            (FM_readLe32(run + 16) & ~13u))
            return CONTRACT_ERROR;
    }
    resident = patch.file + patch.resident_offset;
    for (uint32_t group = 0; group < record->trigger_count; ++group) {
        const uint8_t *table = resident + FM_readLe32(resident + 8) + group * 12u;
        uint32_t first = FM_readLe32(table), count = FM_readLe32(table + 4);
        if (FM_readLe32(table + 8) != record->trigger_sites[group])
            return CONTRACT_ERROR;
        for (uint32_t i = 0; i < count; ++i)
            if (!group_run_ok_record(record, group,
                    resident + FM_readLe32(resident + 12) + (first + i) * 20u))
                return CONTRACT_ERROR;
    }
    status = fm_boot_patch_install(&patch);
    if (status != FM_BOOT_PATCH_OK)
        return status;
    *apply_entry = patch.resident_address + FM_readLe32(resident + 0x18);
    return FM_BOOT_PATCH_OK;
}
#endif
