/* sd-volume-name on the X-T20 2.11 and, through ../xp4, the X-T3 5.11: a card formatted in the camera is named
 * after the camera date, e.g. 2026-10-22, instead of being left unnamed.
 *
 * One entry hook on the card page write. A call that writes one page holding
 * a FAT32 boot sector, at the partition's boot sector or its backup, is
 * answered from a mod-owned copy carrying the date in the BPB label field;
 * the stock buffer is not touched. After the primary boot sector has been
 * written, the root directory's first sector gets the volume-label entry that
 * Windows and macOS read. exFAT and FAT12/16 stay stock: the formatter only
 * accepts a FAT32 boot sector here. SET UP > SAVE DATA SET-UP > FORMAT CARD NAME
 * switches it; the value is save_data.date_card_name on the card (lib/save-data).
 * No camera setting and no firmware state: the card is the only thing written.
 *
 * Path (emulator, xpro-lab docs/research/firmware/card-format.md): SET-UP > FORMAT
 * writes the card through the page-write entry 133 times per format on thread
 * `media`: 122 zero-fill writes over blocks 0..16447, then the MBR (block 0),
 * the boot sector (partition start, 8192 on an 8 GB card), its backup
 * (boot + 6), the two FSInfo sectors and the first FAT sector of each copy.
 * The root directory's first sector is only covered by the zero fill, so the
 * mod writes it itself after the boot sector.
 */
#include "x70mod.h"
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#endif
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"
#include "fm_hook.h"

#define LABEL_BYTES 11
#define SECTOR_BYTES 512
#define LABEL_ATTRIBUTE 0x08
#define EXTENDED_SIGNATURE 0x29
#define BOOT_SIGNATURE 0xaa55

enum {
    BPB_SECTORS_PER_CLUSTER = 0x0d,
    BPB_RESERVED_SECTORS = 0x0e,
    BPB_FAT_COUNT = 0x10,
    BPB_HIDDEN_SECTORS = 0x1c,
    BPB_FAT_SIZE = 0x24,
    BPB_ROOT_CLUSTER = 0x2c,
    BPB_BACKUP_BOOT = 0x32,
    BPB_EXTENDED_SIGNATURE = 0x42,
    BPB_VOLUME_LABEL = 0x47,
    BPB_FILE_SYSTEM = 0x52,
    BPB_BOOT_SIGNATURE = 0x1fe,
};

/* Six fields: two-digit year, month, day, hour, minute, second. */
extern void calendar_read(unsigned char *fields);

/* Diagnostics, read by the tests: entries of the page-write hook, and the
 * boot-sector writes it answered with a label. */
volatile unsigned int sd_volume_name_calls;
volatile unsigned int sd_volume_name_labeled;

/* The labeled boot sector, then the root directory sector: the stock write of
 * the one has returned before the other is built. */
static unsigned char sector_copy[SECTOR_BYTES];
#ifdef XPP_CARDIO_DMA_SAFE
/* Written by the card's DMA engine straight from memory, so the copy is cleaned from the data
 * cache before stock's page write takes it (x100f-212 CONTRACTS.md violation 4: the label could
 * otherwise reach the card stale). Whole 64-byte lines (Cortex-A7). */
static void clean_for_dma(const unsigned char *start, unsigned int bytes)
{
    unsigned int ctr, step;
    unsigned long a, end = (unsigned long)start + bytes;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    step = 4u << ((ctr >> 16) & 0xfu);
    __asm__ volatile("dsb" ::: "memory");
    for (a = (unsigned long)start & ~(unsigned long)(step - 1u); a < end; a += step)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(a) : "memory");
    __asm__ volatile("dsb" ::: "memory");
}
#else
#define clean_for_dma(start, bytes) ((void)0)
#endif

/* Declared by FM_HOOK_ENTRY_ARGS, which follows the first use. */
void card_write_pages_hook_stock(void);

static unsigned int read_le16(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8);
}

static unsigned int read_le32(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8) |
           ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24);
}

/* A FAT32 boot sector, as the formatter writes it: 512-byte sector signature,
 * extended boot signature and the file-system type. */
static int is_fat32_boot_sector(const unsigned char *sector)
{
    static const char file_system[] = "FAT32   ";
    unsigned int index;

    if (sector[BPB_BOOT_SIGNATURE] != (BOOT_SIGNATURE & 0xff) ||
        sector[BPB_BOOT_SIGNATURE + 1] != (BOOT_SIGNATURE >> 8) ||
        sector[BPB_EXTENDED_SIGNATURE] != EXTENDED_SIGNATURE)
        return 0;
    for (index = 0; index < sizeof(file_system) - 1; index++)
        if (sector[BPB_FILE_SYSTEM + index] != (unsigned char)file_system[index])
            return 0;
    return 1;
}

static void two_digits(char *output, unsigned int value)
{
    output[0] = (char)('0' + value / 10 % 10);
    output[1] = (char)('0' + value % 10);
}

/* YYYY-MM-DD from the camera date, space padded to the 11-byte FAT label. */
static void date_label(char *label)
{
    unsigned char fields[6];
    unsigned int position = 0;

    calendar_read(fields);
    label[position++] = '2';
    label[position++] = '0';
    two_digits(label + position, fields[0]);
    position += 2;
    label[position++] = '-';
    two_digits(label + position, fields[1]);
    position += 2;
    label[position++] = '-';
    two_digits(label + position, fields[2]);
    position += 2;
    while (position < LABEL_BYTES)
        label[position++] = ' ';
}

/* First sector of the root directory, from a FAT32 boot sector at the
 * partition start. */
static unsigned int root_directory_block(const unsigned char *sector)
{
    unsigned int hidden = read_le32(sector + BPB_HIDDEN_SECTORS);
    unsigned int reserved = read_le16(sector + BPB_RESERVED_SECTORS);
    unsigned int fats = sector[BPB_FAT_COUNT];
    unsigned int fat_size = read_le32(sector + BPB_FAT_SIZE);
    unsigned int root_cluster = read_le32(sector + BPB_ROOT_CLUSTER);
    unsigned int per_cluster = sector[BPB_SECTORS_PER_CLUSTER];

    return hidden + reserved + fats * fat_size + (root_cluster - 2) * per_cluster;
}

static void write_root_label(int device, unsigned int root_block)
{
    unsigned int index;

    for (index = 0; index < SECTOR_BYTES; index++)
        sector_copy[index] = 0;
    date_label((char *)sector_copy);
    sector_copy[LABEL_BYTES] = LABEL_ATTRIBUTE;
    clean_for_dma(sector_copy, SECTOR_BYTES);
    FM_ENTRY_ARGS_STOCK(card_write_pages_hook, int (int, unsigned int, unsigned long long, const void *))
        (device, root_block, 1, sector_copy);
}

int card_write_pages_hook(unsigned int *args)
{
    const unsigned char *buffer = (const unsigned char *)args[4];
    unsigned int device = args[0], block = args[1], index;
    unsigned int hidden, backup;
    int primary, status;

    sd_volume_name_calls++;
    if (!save_data_date_card_name || args[2] != 1 || args[3] != 0 || buffer == 0)
        return 0;
    if (!is_fat32_boot_sector(buffer))
        return 0;
    hidden = read_le32(buffer + BPB_HIDDEN_SECTORS);
    backup = read_le16(buffer + BPB_BACKUP_BOOT);
    primary = block == hidden;
    if (!primary && (backup == 0 || block != hidden + backup))
        return 0;
    for (index = 0; index < SECTOR_BYTES; index++)
        sector_copy[index] = buffer[index];
    date_label((char *)sector_copy + BPB_VOLUME_LABEL);
    args[4] = (unsigned int)sector_copy;
    clean_for_dma(sector_copy, SECTOR_BYTES);
    status = FM_ENTRY_ARGS_STOCK(card_write_pages_hook, int (int, unsigned int, unsigned long long, const void *))
        (device, block, 1, sector_copy);
    if (primary && status == 0)
        write_root_label((int)device, root_directory_block(buffer));
    sd_volume_name_labeled++;
    args[0] = (unsigned int)status;
    return 1;
}

/* SET UP > SAVE DATA SET-UP > FORMAT CARD NAME, declared as on X70: lib/menu-save-data's
 * X-T20 side puts it on that page, shows the choice whose value is
 * save_data_date_card_name and saves the section when a new one is chosen. */
static const struct x70_setting_choice sd_volume_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const sd_volume_labels[] = {"ON", "OFF"};
#if defined(FM_XT20_STOCK_MENU)
#define SD_VOLUME_NAME_TITLE "CARD LABEL ON FORMAT"
#elif defined(XPP_MENU_SHORT_TITLES)    /* the engine cuts titles to 15 characters (x100f-212): a clean short one */
#define SD_VOLUME_NAME_TITLE "DATED CARD NAME"
#else
#define SD_VOLUME_NAME_TITLE "FORMAT CARD NAME"
#endif
X70_MENU_ITEM(sd_volume_name_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(card_label_on_format),
#endif
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(1), .label = SD_VOLUME_NAME_TITLE,
    .file = &save_data_settings, .value = &save_data_date_card_name,
    .changed = FM_saveData_dateCardNameChanged,
    .choices = sd_volume_choices, .choice_labels = sd_volume_labels, .set_up_reset = 1,
};

FM_HOOK_ENTRY_ARGS(card_write_pages, card_write_pages_hook);
