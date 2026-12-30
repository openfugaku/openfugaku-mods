#include <assert.h>
#include <string.h>
#include "fm_boot_patch_format.h"

int main(void)
{
    FM_PatchCrcTable table = {0}, other = {0};
    struct fm_boot_patch_crc crc;
    struct fm_boot_patch patch;
    uint8_t file[FM_BOOT_PATCH_HEADER_SIZE + 9] = {0};
    const char data[] = "123456789";

    memcpy(file + FM_BOOT_PATCH_HEADER_SIZE, data, 9);
    for (uint32_t i = 0; i <= sizeof(file); ++i) {
        FM_BootFormat_start(&table, &crc);
        FM_BootFormat_feed(&table, &crc, file, i);
        assert(FM_BootFormat_bytes(&other, data, 9) == 0xcbf43926u);
        FM_BootFormat_feed(&table, &crc, file + i, sizeof(file) - i);
        assert(crc.length == sizeof(file));
        assert(~crc.value == 0xcbf43926u);
    }
    assert(FM_BootFormat_parse(&table, file, sizeof(file), "x70-110", &crc, &patch)
           == FM_BOOT_PATCH_ERROR_MAGIC);
    assert(patch.error_field == FM_BOOT_PATCH_FIELD_MAGIC);
    return 0;
}
