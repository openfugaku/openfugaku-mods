/* No FM_CardioMedium here: these hooks adapt stock format operations. */
/* Name cards formatted in the camera after the camera date, e.g. 2026-10-22.
 * The stock formatter's sector writes pass through here. FAT boot sectors
 * get the label in their BPB, and the root folder gets the volume-label
 * entry that Windows and macOS read. exFAT gets its root volume-label entry.
 * Without a valid camera date the stock label is kept. */
#include "api.h"
#include "fm_features.h"
#include "x70mod.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "x70_save_data.h"
#include "drivers/rtc/calendar_context.h"
#include "storage/fs/fs_volume_state.h"

void calendar_read_wrapper(struct calendar_fields *fields);

#define SD_VOLUME_LABEL_BYTES 11
#define SD_VOLUME_SECTOR_BYTES 512
#define SD_VOLUME_LABEL_ATTRIBUTE 0x08

static struct calendar_fields sd_volume_date;
static int sd_volume_date_loaded;
/* A FAT root folder awaiting its label entry; written again after any later
 * format write that clears it. */
X70_SHARED volatile int sd_volume_root_device = -1;
X70_SHARED volatile unsigned int sd_volume_root_page;
X70_SHARED unsigned char sd_volume_root_sector[SD_VOLUME_SECTOR_BYTES];

static int sd_volume_load_date(void)
{
    if (!sd_volume_date_loaded) {
        sd_volume_date.year = 0;
        sd_volume_date.month = 0;
        sd_volume_date.day = 0;
        sd_volume_date.hour = 0;
        sd_volume_date.minute = 0;
        sd_volume_date.second = 0;
        calendar_read_wrapper(&sd_volume_date);
        sd_volume_date_loaded = 1;
    }
    return sd_volume_date.year <= 99 && sd_volume_date.month >= 1 && sd_volume_date.month <= 12 &&
           sd_volume_date.day >= 1 && sd_volume_date.day <= 31;
}

static unsigned int sd_volume_pair(char *output, unsigned int value)
{
    output[0] = (char)('0' + value / 10 % 10);
    output[1] = (char)('0' + value % 10);
    return 2;
}

/* YYYY-MM-DD, space-padded to the 11-byte FAT label field. */
static void sd_volume_label(char *label)
{
    unsigned int position = 0;
    position += sd_volume_pair(label + position, 20);
    position += sd_volume_pair(label + position, sd_volume_date.year);
    label[position++] = '-';
    position += sd_volume_pair(label + position, sd_volume_date.month);
    label[position++] = '-';
    position += sd_volume_pair(label + position, sd_volume_date.day);
    while (position < SD_VOLUME_LABEL_BYTES) label[position++] = ' ';
}

static unsigned int sd_volume_read_le32(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8) |
           ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24);
}

static unsigned int sd_volume_read_le16(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8);
}

static int sd_volume_is_exfat_root(const unsigned char *sector)
{
    return sector[0] == 0x03 && sector[0x20] == 0x81 && sector[0x40] == 0x82;
}

static void sd_volume_name_exfat_root(unsigned char *sector, const char *label)
{
    unsigned int length = SD_VOLUME_LABEL_BYTES, index;
    while (length > 0 && label[length - 1] == ' ') length--;
    sector[0] = 0x83;
    sector[1] = (unsigned char)length;
    for (index = 0; index < SD_VOLUME_LABEL_BYTES; index++) {
        sector[2 + index * 2] = index < length ? (unsigned char)label[index] : 0;
        sector[3 + index * 2] = 0;
    }
}

/* BPB label offset, or -1 when the sector is not a FAT boot sector. */
static int sd_volume_fat_label_offset(const unsigned char *sector)
{
    if (sector[3] == 'E' && sector[4] == 'X' && sector[5] == 'F' &&
        sector[6] == 'A' && sector[7] == 'T') return -1;
    if (sector[0x42] == 0x29 && sector[0x11] == 0 && sector[0x12] == 0 &&
        sector[0x52] == 'F' && sector[0x53] == 'A' && sector[0x54] == 'T' &&
        sector[0x55] == '3' && sector[0x56] == '2')
        return 0x47;
    if (sector[0x26] == 0x29 && (sector[0x11] != 0 || sector[0x12] != 0) &&
        sector[0x36] == 'F' && sector[0x37] == 'A' && sector[0x38] == 'T' &&
        sector[0x39] == '1' &&
        (sector[0x3a] == '2' || sector[0x3a] == '6'))
        return 0x2b;
    return -1;
}

/* First page of the root folder, from the boot sector at partition page. */
static unsigned int sd_volume_fat_root_page(const unsigned char *sector, unsigned int partition, int fat32)
{
    unsigned int reserved = sd_volume_read_le16(sector + 0x0e), fats = sector[0x10];
    if (fat32)
        return partition + reserved + fats * sd_volume_read_le32(sector + 0x24) +
               (sd_volume_read_le32(sector + 0x2c) - 2) * sector[0x0d];
    return partition + reserved + fats * sd_volume_read_le16(sector + 0x16);
}

static void sd_volume_write_root_label(int device)
{
    unsigned int index;
    for (index = 0; index < SD_VOLUME_SECTOR_BYTES; index++) sd_volume_root_sector[index] = 0;
    sd_volume_label((char *)sd_volume_root_sector);
    sd_volume_root_sector[SD_VOLUME_LABEL_BYTES] = SD_VOLUME_LABEL_ATTRIBUTE;
    fs_write_device_pages(device, sd_volume_root_page, 1, sd_volume_root_sector);
}

static void sd_volume_apply_name(int device, int page, unsigned char *sector)
{
    char label[SD_VOLUME_LABEL_BYTES];
    int offset;
    unsigned int partition, backup, root_page, index;

    if (sd_volume_is_exfat_root(sector)) {
        const struct FsVolumeDescriptor *volume = &fs_controller_state.volumes[device];
        if (volume->root_cluster < 2) return;
        root_page = volume->data_page + (volume->root_cluster - 2) * volume->sectors_per_cluster;
        if (page < 0 || (unsigned int)page != root_page || !sd_volume_load_date()) return;
        sd_volume_label(label);
        sd_volume_name_exfat_root(sector, label);
        return;
    }

    offset = sd_volume_fat_label_offset(sector);
    if (offset < 0 || page < 0) return;
    partition = sd_volume_read_le32(sector + 0x1c);
    backup = offset == 0x47 ? sd_volume_read_le16(sector + 0x32) : 0;
    if ((unsigned int)page != partition &&
        (backup == 0 || (unsigned int)page != partition + backup)) return;
    if (!sd_volume_load_date()) return;
    sd_volume_label(label);
    for (index = 0; index < SD_VOLUME_LABEL_BYTES; index++)
        sector[offset + index] = (unsigned char)label[index];
    if ((unsigned int)page == partition) {
        sd_volume_root_device = device;
        sd_volume_root_page = sd_volume_fat_root_page(sector, partition, offset == 0x47);
    }
}

int fs_write_operation_pages(int device, int page, unsigned int count, const void *buffer)
{
    int status, labeled = 0;
    if (page == 0 && count == 1) {
        /* A format starts with the partition table: read the date once. */
        sd_volume_date_loaded = 0;
        sd_volume_root_device = -1;
    }
    if (save_data_date_card_name && !FM_FEATURE_HIDDEN() && count == 1 && buffer != 0) {
        labeled = sd_volume_root_device == -1;
        sd_volume_apply_name(device, page, (unsigned char *)buffer);
        labeled = labeled && sd_volume_root_device != -1;
    }
    status = fs_write_device_pages(device, page, count, buffer) == 0 ? 0 : 0x101;
    if (status == 0 && sd_volume_root_device == device &&
        (labeled || (page >= 0 && (unsigned int)page <= sd_volume_root_page &&
                     sd_volume_root_page < (unsigned int)page + count)))
        sd_volume_write_root_label(device);
    return status;
}

FM_OVERRIDE(fs_write_operation_pages);

static const struct FM_ActionChoiceDeclaration sd_volume_choices[] = {{"ON", 1}, {"OFF", 0}};
FM_ACTION(sd_volume_name, .label = "FORMAT CARD NAME",
          .value = &save_data_date_card_name, FM_CHOICES(sd_volume_choices),
          .settings = &save_data_settings);
FM_MENU(sd_volume_name, VALUE(sd_volume_name));
FM_MENU_ATTACH(sd_volume_name, IN(save_data), ORDER(1));

FM_FEATURE("FORMAT CARD NAME");
