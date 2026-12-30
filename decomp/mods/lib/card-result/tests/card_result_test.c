/* card_result against an in-memory card. FatFs opens the file and this test
 * answers the extent map; the block device owns the sectors. */
#include "card_result.h"
#include "x70_checksum.h"

#include <string.h>

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)
#define SECTORS 4u

static unsigned char card[SECTORS][512];
static unsigned int file_sectors = SECTORS;
static unsigned int next_lba;
static int corrupt_readback;

static void reset(void)
{
    static const char magic[8] = CARD_RESULT_MAGIC;
    for (unsigned int sector = 0; sector < SECTORS; ++sector) {
        memcpy(card[sector], magic, 8);
        card[sector][8] = (unsigned char)sector;
        card[sector][9] = card[sector][10] = card[sector][11] = 0;
        memset(card[sector] + 12, CARD_RESULT_FILL, 500);
    }
    next_lba = 0;
    corrupt_readback = 0;
    file_sectors = SECTORS;
}

static int device_read(void *context, uint32_t lba, uint32_t sectors, void *data)
{
    (void)context;
    if (lba + sectors > SECTORS)
        return -1;
    memcpy(data, card[lba], (size_t)sectors * 512);
    return 0;
}

static int device_write(void *context, uint32_t lba, uint32_t sectors, const void *data)
{
    (void)context;
    if (lba + sectors > SECTORS)
        return -1;
    memcpy(card[lba], data, (size_t)sectors * 512);
    if (corrupt_readback)
        card[lba][0] ^= 0xff;
    return 0;
}

/* card_result's write callback, one sector at a time. */
static int sector_write(void *context, uint32_t lba, const uint8_t data[512])
{
    return device_write(context, lba, 1, data);
}

static const struct x70_fatfs_block_device device = {
    .sector_count = SECTORS,
    .read = device_read,
    .write = device_write,
};

/* f_size is the FatFs macro over the open file; the extent map below hands
 * out the sectors. */
FRESULT f_open(FIL *file, const TCHAR *path, BYTE mode)
{
    (void)path;
    (void)mode;
    next_lba = 0;
    file->obj.objsize = (FSIZE_t)file_sectors * 512;
    return FR_OK;
}

int x70_fatfs_next_extent(FIL *file, uint32_t max_sectors, uint32_t *lba, uint32_t *sectors)
{
    (void)file;
    (void)max_sectors;
    if (next_lba >= file_sectors) {
        *sectors = 0;
        return 0;
    }
    *lba = next_lba++;
    *sectors = 1;
    return 0;
}

int main(void)
{
    struct x70_fatfs volume = {.device = &device};
    struct card_result_file file;
    unsigned char header[512], other[512], data[512], scratch[512];
    uint32_t index = 99;

    memset(header, 0x22, sizeof header);
    memset(other, 0x33, sizeof other);
    memset(data, 0x11, sizeof data);

    /* Open requires the exact size and a fresh first sector. */
    reset();
    file_sectors = SECTORS - 1;
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", SECTORS * 512, sector_write, 0, scratch)
          == CARD_RESULT_SIZE);
    reset();
    card[0][12] = 0;
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", SECTORS * 512, sector_write, 0, scratch)
          == CARD_RESULT_HEADER);
    reset();
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", 1000, sector_write, 0, scratch)
          == CARD_RESULT_SIZE);

    /* The first header write needs the fresh sector; later ones need the
     * bytes written last time. */
    reset();
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", SECTORS * 512, sector_write, 0, scratch)
          == CARD_RESULT_OK);
    CHECK(card_result_write_header(&file, header, scratch) == CARD_RESULT_OK);
    CHECK(memcmp(card[0], header, sizeof header) == 0);
    CHECK(card_result_write_header(&file, header, scratch) == CARD_RESULT_OK);
    card[0][100] ^= 1;
    CHECK(card_result_write_header(&file, other, scratch) == CARD_RESULT_HEADER);

    /* Data sectors append in order until the file is full. */
    reset();
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", SECTORS * 512, sector_write, 0, scratch)
          == CARD_RESULT_OK);
    CHECK(card_result_append(&file, data, &index, scratch) == CARD_RESULT_OK && index == 1);
    CHECK(memcmp(card[1], data, sizeof data) == 0);
    CHECK(card_result_append(&file, data, &index, scratch) == CARD_RESULT_OK && index == 2);
    CHECK(card_result_append(&file, data, &index, scratch) == CARD_RESULT_OK && index == 3);
    CHECK(card_result_append(&file, data, &index, scratch) == CARD_RESULT_FULL);

    /* A sector that is no longer fresh is never overwritten. */
    reset();
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", SECTORS * 512, sector_write, 0, scratch)
          == CARD_RESULT_OK);
    memset(card[1], 0, 512);
    CHECK(card_result_append(&file, data, &index, scratch) == CARD_RESULT_PATTERN);
    memset(card[1], CARD_RESULT_FILL, 512);

    /* Every write is read back. */
    reset();
    CHECK(card_result_open(&file, &volume, "FFRESULT.BIN", SECTORS * 512, sector_write, 0, scratch)
          == CARD_RESULT_OK);
    corrupt_readback = 1;
    CHECK(card_result_append(&file, data, &index, scratch) == CARD_RESULT_READBACK);

    (void)x70_crc32;
    return 0;
}
