/* x70_fatfs_store_overwrite on a synthetic FAT32 volume whose first clusters
 * are all in use, as on an SD card that holds photos. The overwrite is one
 * device write and reads no FAT sector; creating a file reads the FAT from
 * its start to the first free cluster. */
#include "x70_fatfs_store_overwrite.h"

#include <stdio.h>
#include <string.h>

enum {
    SECTOR_SIZE = 512,
    RESERVED_SECTORS = 32,
    FAT_SECTORS = 512,
    ROOT_SECTOR = RESERVED_SECTORS + FAT_SECTORS,
    TOTAL_SECTORS = ROOT_SECTOR + 65526,
    RECORD_CLUSTER = 3,
    SHORT_CLUSTER = 4,
    /* Clusters 2 to USED_CLUSTERS hold data. */
    USED_CLUSTERS = 40000,
    USED_FAT_SECTORS = USED_CLUSTERS / 128,
    RECORD_SIZE = 96,
    WRITTEN = 32,
};

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

static struct {
    uint32_t lba;
    unsigned char data[SECTOR_SIZE];
} written[WRITTEN];
static unsigned int written_count, reads, fat_reads, writes, syncs;
static uint32_t last_write;

static void write_le(unsigned char *bytes, unsigned int value, unsigned int size)
{
    for (unsigned int index = 0; index < size; ++index) {
        bytes[index] = (unsigned char)value;
        value >>= 8;
    }
}

static void directory_entry(unsigned char *entry, const char *name,
                            unsigned int cluster, unsigned int size)
{
    memcpy(entry, name, 11);
    entry[11] = 0x20;
    write_le(entry + 26, cluster, 2);
    write_le(entry + 28, size, 4);
}

static void original(uint32_t lba, unsigned char *sector)
{
    memset(sector, 0, SECTOR_SIZE);
    if (lba == 0) {
        sector[0] = 0xeb;
        sector[2] = 0x90;
        write_le(sector + 11, SECTOR_SIZE, 2);
        sector[13] = 1;
        write_le(sector + 14, RESERVED_SECTORS, 2);
        sector[16] = 1;
        sector[21] = 0xf8;
        write_le(sector + 32, TOTAL_SECTORS, 4);
        write_le(sector + 36, FAT_SECTORS, 4);
        write_le(sector + 44, 2, 4);
        memcpy(sector + 82, "FAT32   ", 8);
        write_le(sector + 510, 0xaa55, 2);
    } else if (lba >= RESERVED_SECTORS && lba < ROOT_SECTOR) {
        unsigned int first = (lba - RESERVED_SECTORS) * 128u;
        for (unsigned int index = 0; index < 128u; ++index)
            if (first + index <= USED_CLUSTERS)
                write_le(sector + index * 4u,
                         first + index ? 0x0fffffffu : 0x0ffffff8u, 4);
    } else if (lba == ROOT_SECTOR) {
        directory_entry(sector, "HEALTH  JSN", RECORD_CLUSTER, RECORD_SIZE);
        directory_entry(sector + 32, "SHORT   JSN", SHORT_CLUSTER, 10);
    } else if (lba == ROOT_SECTOR + RECORD_CLUSTER - 2) {
        memset(sector, 'o', RECORD_SIZE);
    }
}

static int read_sectors(void *context, uint32_t lba, uint32_t count, void *output)
{
    unsigned char *sector = output;
    (void)context;
    for (; count; --count, ++lba, sector += SECTOR_SIZE) {
        unsigned int index;
        ++reads;
        if (lba >= RESERVED_SECTORS && lba < ROOT_SECTOR) ++fat_reads;
        original(lba, sector);
        for (index = 0; index < written_count; ++index)
            if (written[index].lba == lba)
                memcpy(sector, written[index].data, SECTOR_SIZE);
    }
    return 0;
}

static int write_sectors(void *context, uint32_t lba, uint32_t count, const void *input)
{
    const unsigned char *sector = input;
    (void)context;
    for (; count; --count, ++lba, sector += SECTOR_SIZE) {
        unsigned int index;
        ++writes;
        last_write = lba;
        for (index = 0; index < written_count && written[index].lba != lba; ++index) {}
        if (index == WRITTEN) return -1;
        if (index == written_count) ++written_count;
        written[index].lba = lba;
        memcpy(written[index].data, sector, SECTOR_SIZE);
    }
    return 0;
}

static int sync_device(void *context)
{
    (void)context;
    ++syncs;
    return 0;
}

static const struct x70_fatfs_block_device device = {
    .sector_count = TOTAL_SECTORS, .read = read_sectors, .write = write_sectors,
    .sync = sync_device,
};
static struct x70_fatfs file_system;
static struct x70_fatfs_store store;
static unsigned char scratch[SECTOR_SIZE];

static void mount(void)
{
    CHECK(x70_fatfs_mount(&file_system, &device) == FR_OK);
    x70_fatfs_store_init(&store, &file_system);
    reads = fat_reads = writes = syncs = 0;
}

static void overwrite_is_one_sector_write(void)
{
    char record[RECORD_SIZE], back[RECORD_SIZE + 8];
    const struct x70_ota_file_ops *ops;
    uint32_t size = 0;
    void *file;
    mount();
    memset(record, 'n', sizeof record);
    CHECK(x70_fatfs_store_overwrite(&store, "HEALTH.JSN", record, sizeof record, scratch) == 0);
    CHECK(writes == 1);
    CHECK(last_write == ROOT_SECTOR + RECORD_CLUSTER - 2);
    CHECK(syncs == 1);
    CHECK(fat_reads == 0);
    /* The file reads back whole after a remount, at its old size. */
    x70_fatfs_unmount(&file_system);
    mount();
    ops = x70_fatfs_store_ops(&store);
    CHECK(ops->size(ops->context, "HEALTH.JSN", &size) == 0 && size == RECORD_SIZE);
    CHECK(ops->open(ops->context, "HEALTH.JSN", X70_OTA_OPEN_READ, &file) == 0);
    CHECK(ops->read(ops->context, file, back, sizeof back) == RECORD_SIZE);
    CHECK(!memcmp(back, record, RECORD_SIZE));
    CHECK(ops->close(ops->context, file) == 0);
    CHECK(writes == 0);
    x70_fatfs_unmount(&file_system);
}

static void other_files_are_refused_unwritten(void)
{
    char record[RECORD_SIZE] = {0};
    mount();
    CHECK(x70_fatfs_store_overwrite(&store, "ABSENT.JSN", record, sizeof record, scratch)
          == X70_OTA_ERROR_MISSING);
    CHECK(x70_fatfs_store_overwrite(&store, "SHORT.JSN", record, sizeof record, scratch)
          == X70_OTA_ERROR_SIZE);
    CHECK(x70_fatfs_store_overwrite(&store, "HEALTH.JSN", record, sizeof record - 1, scratch)
          == X70_OTA_ERROR_SIZE);
    CHECK(x70_fatfs_store_overwrite(&store, "HEALTH.JSN", record, 0, scratch) == X70_OTA_ERROR_IO);
    CHECK(writes == 0 && syncs == 0);
    /* Every handle is free again. */
    CHECK(x70_fatfs_store_overwrite(&store, "HEALTH.JSN", record, sizeof record, scratch) == 0);
    x70_fatfs_unmount(&file_system);
}

/* Why the boot path overwrites: FatFs does not trust FAT32's next-free hint
 * (FF_FS_NOFSINFO), so a new file's cluster is found by reading the FAT from
 * its start. */
static void creating_a_file_reads_the_used_part_of_the_fat(void)
{
    const struct x70_ota_file_ops *ops;
    void *file;
    mount();
    ops = x70_fatfs_store_ops(&store);
    CHECK(ops->open(ops->context, "HEALTH.JS~", X70_OTA_OPEN_WRITE, &file) == 0);
    CHECK(ops->write(ops->context, file, "x", 1) == 0);
    CHECK(ops->close(ops->context, file) == 0);
    CHECK(fat_reads >= USED_FAT_SECTORS);
    CHECK(writes > 1);
    x70_fatfs_unmount(&file_system);
}

int main(void)
{
    overwrite_is_one_sector_write();
    other_files_are_refused_unwritten();
    creating_a_file_reads_the_used_part_of_the_fat();
    if (!failures) printf("ok\n");
    return failures != 0;
}
