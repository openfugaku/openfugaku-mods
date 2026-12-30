#include "x70_fatfs.h"

#include <assert.h>
#include <string.h>

enum {
    SECTOR_SIZE = 512,
    RESERVED_SECTORS = 32,
    FAT_SECTORS = 512,
    ROOT_SECTOR = RESERVED_SECTORS + FAT_SECTORS,
    TOTAL_SECTORS = ROOT_SECTOR + 65526,
};

static void write_le(unsigned char *bytes, unsigned int value, unsigned int size)
{
    for (unsigned int index = 0; index < size; ++index) {
        bytes[index] = (unsigned char)value;
        value >>= 8;
    }
}

/* Only the boot sector, first FAT sector, root and file have content. */
static int read_sectors(void *context, uint32_t lba, uint32_t count, void *output)
{
    (void)context;
    unsigned char *sector = output;
    for (uint32_t offset = 0; offset < count; ++offset, sector += SECTOR_SIZE) {
        memset(sector, 0, SECTOR_SIZE);
        switch (lba + offset) {
        case 0:
            sector[0] = 0xeb;
            sector[2] = 0x90;
            write_le(sector + 11, SECTOR_SIZE, 2);
            sector[13] = 1;  /* sectors per cluster */
            write_le(sector + 14, RESERVED_SECTORS, 2);
            sector[16] = 1;  /* FAT copies */
            sector[21] = 0xf8;
            write_le(sector + 32, TOTAL_SECTORS, 4);
            write_le(sector + 36, FAT_SECTORS, 4);
            write_le(sector + 44, 2, 4);  /* root cluster */
            memcpy(sector + 82, "FAT32   ", 8);
            write_le(sector + 510, 0xaa55, 2);
            break;
        case RESERVED_SECTORS:
            write_le(sector, 0x0ffffff8, 4);
            write_le(sector + 4, 0x0fffffff, 4);
            write_le(sector + 8, 0x0fffffff, 4);  /* root */
            write_le(sector + 12, 4, 4);         /* first file cluster */
            write_le(sector + 16, 0x0fffffff, 4); /* last file cluster */
            break;
        case ROOT_SECTOR:
            memcpy(sector, "CHECK   TXT", 11);
            sector[11] = 0x20;
            write_le(sector + 26, 3, 2);
            write_le(sector + 28, SECTOR_SIZE + 8, 4);
            break;
        case ROOT_SECTOR + 1:
            memset(sector, 'a', SECTOR_SIZE);
            break;
        case ROOT_SECTOR + 2:
            memset(sector, 'b', SECTOR_SIZE);
            break;
        }
    }
    return 0;
}

int main(void)
{
    const struct x70_fatfs_block_device device = {
        .sector_count = TOTAL_SECTORS, .read = read_sectors,
    };
    struct x70_fatfs file_system;
    FIL file;
    unsigned char bytes[SECTOR_SIZE + 16];
    uint32_t received;
    assert(x70_fatfs_mount(&file_system, &device) == FR_OK);
    assert(f_open(&file, "CHECK.TXT", FA_READ) == FR_OK);
    assert(x70_fatfs_read(&file, bytes, sizeof bytes, &received) == FR_OK);
    assert(received == SECTOR_SIZE + 8);
    for (uint32_t index = 0; index < received; ++index)
        assert(bytes[index] == (index < SECTOR_SIZE ? 'a' : 'b'));
    assert(x70_fatfs_read(&file, bytes, sizeof bytes, &received) == FR_OK);
    assert(received == 0);
    assert(f_close(&file) == FR_OK);
    x70_fatfs_unmount(&file_system);
    return 0;
}
