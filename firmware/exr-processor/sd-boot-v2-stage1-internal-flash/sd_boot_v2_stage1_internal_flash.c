/* EXR II NAND bootloader: mount the card, load FM_EXR2.BIN, and call it.
 *
 * Facts patched by the block builder and tools/sd-card-loaders live in
 * sd_boot_v2_autostart_config. Nothing here is specific to a firmware address.
 */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#include "x70_ota_cycles.h"

#ifdef FM_SD_BOOT_PROGRESS
#include "sd_progress.h"
#define SD_PROGRESS(step) fm_sd_progress_rom(step)
#else
#define SD_PROGRESS(step) ((void)0)
#endif

struct sd_boot_v2_autostart_facts {
    u32 mount;
    u32 open;
    u32 read;
    u32 load_address;
    u32 load_limit;
    u32 original_entry;
    u32 power_hold;
    u32 command_table;
    u32 command_table_destination;
    u32 command_table_bytes;
    u32 filesystem_pointer;
    u32 power_hold_mask;
};

extern const volatile struct sd_boot_v2_autostart_facts sd_boot_v2_autostart_config;

/* The ROM's FAT volume record. Its field offsets and 0x30-byte size are
 * defined by boot_fs_mount (0x80001ba0) and its callers. */
struct boot_fat_volume {
    u8 fat_type;
    u8 sectors_per_cluster;
    u8 file_open;
    u8 sector_in_cluster;
    u32 reserved04;
    u8 *directory_record;
    u32 cluster_count;
    u32 volume_start_sector;
    u32 root_location;
    u32 first_data_sector;
    u32 file_position;
    u32 file_size;
    u32 start_cluster;
    u32 current_cluster;
    u32 current_sector;
};

typedef u32 (*mount_fn)(struct boot_fat_volume *);
typedef u32 (*open_fn)(const char *);
typedef u32 (*read_fn)(void *, u32, u16 *);

static const char stage2_name[] = "FM_EXR2.BIN";
u8 exr2_command_table_save[0x80];

static void clear_volume(struct boot_fat_volume *volume)
{
    u32 *words = (u32 *)volume;
    u32 index;
    for (index = 0; index < sizeof(*volume) / 4; ++index)
        words[index] = 0;
}

static void save_command_table(const volatile struct sd_boot_v2_autostart_facts *facts)
{
    u8 *destination = (u8 *)facts->command_table_destination;
    u32 index;
    for (index = 0; index < facts->command_table_bytes; ++index) {
        exr2_command_table_save[index] = destination[index];
        destination[index] = ((const u8 *)facts->command_table)[index];
    }
}

static void restore_command_table(const volatile struct sd_boot_v2_autostart_facts *facts)
{
    u8 *destination = (u8 *)facts->command_table_destination;
    u32 index;
    for (index = 0; index < facts->command_table_bytes; ++index)
        destination[index] = exr2_command_table_save[index];
}

/* Returns the stage-2 entry address, or zero when stock stage 1 must run. */
u32 sd_boot_v2_autostart_main(void)
{
    const volatile struct sd_boot_v2_autostart_facts *facts = &sd_boot_v2_autostart_config;
    struct boot_fat_volume volume;
    u16 actual;
    u32 attempt;
    u32 offset;
    u32 size;
    u32 result = 0;
    u32 saved_filesystem_pointer;

    *(volatile u32 *)facts->power_hold |= facts->power_hold_mask;
    save_command_table(facts);
    saved_filesystem_pointer = *(volatile u32 *)facts->filesystem_pointer;

    SD_PROGRESS(FM_SD_PROGRESS_ROM_MOUNT);
    for (attempt = 0; attempt < 3; ++attempt) {
        u32 mount_result;
        clear_volume(&volume);
        (void)fm_boot_cycles_snapshot();
        mount_result = ((mount_fn)facts->mount)(&volume);
        fm_boot_cycles_restart();
        if (mount_result == 0)
            break;
        SD_PROGRESS(FM_SD_PROGRESS_ROM_MOUNT);
    }
    if (attempt == 3)
        goto done;

    SD_PROGRESS(FM_SD_PROGRESS_ROM_OPEN);
    if (((open_fn)facts->open)(stage2_name) != 0) {
        SD_PROGRESS(FM_SD_PROGRESS_ROM_OPEN);
        goto done;
    }
    size = volume.file_size;
    if (size == 0 || size > facts->load_limit)
        goto done;

    SD_PROGRESS(FM_SD_PROGRESS_ROM_READ);
    for (offset = 0; offset < size; ) {
        u32 chunk = size - offset;
        if (chunk > 0x8000)
            chunk = 0x8000;
        actual = 0;
        if (((read_fn)facts->read)(
                (void *)(facts->load_address + offset), chunk, &actual) != 0
                || actual != chunk) {
            SD_PROGRESS(FM_SD_PROGRESS_ROM_READ);
            goto done;
        }
        offset += chunk;
    }
    result = facts->load_address;
    SD_PROGRESS(FM_SD_PROGRESS_STAGE2_LOAD);
done:
    restore_command_table(facts);
    *(volatile u32 *)facts->filesystem_pointer = saved_filesystem_pointer;
    return result;
}
