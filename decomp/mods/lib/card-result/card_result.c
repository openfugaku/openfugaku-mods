#include "card_result.h"
#include "x70_checksum.h"

static int fresh(const uint8_t *sector, uint32_t index)
{
    static const char magic[8] = CARD_RESULT_MAGIC;
    for (unsigned n = 0; n < 8; ++n)
        if (sector[n] != (uint8_t)magic[n]) return 0;
    uint32_t found = (uint32_t)sector[8] | (uint32_t)sector[9] << 8 |
                     (uint32_t)sector[10] << 16 | (uint32_t)sector[11] << 24;
    if (found != index) return 0;
    for (unsigned n = 12; n < 512; ++n)
        if (sector[n] != CARD_RESULT_FILL) return 0;
    return 1;
}

static int read_sector(const struct card_result_file *file, uint32_t lba, uint8_t scratch[512])
{
    const struct x70_fatfs_block_device *device = file->volume->device;
    return device->read(device->context, lba, 1, scratch);
}

/* Write, then read back: a sector only counts once the card returns it. */
static int put(struct card_result_file *file, uint32_t lba, const uint8_t data[512],
               uint8_t scratch[512])
{
    int result = file->write(file->context, lba, data);
    if (result) return result;
    result = read_sector(file, lba, scratch);
    if (result) return result;
    for (unsigned n = 0; n < 512; ++n)
        if (scratch[n] != data[n]) return CARD_RESULT_READBACK;
    return CARD_RESULT_OK;
}

/* Map the file's next sector. Clusters are followed through the FAT as the
 * writer advances, so no sector table is kept. */
static int next_lba(struct card_result_file *file, uint32_t *lba)
{
    if (!file->extent_left) {
        uint32_t count = 0;
        int result = x70_fatfs_next_extent(&file->cursor, file->sectors,
                                           &file->extent_lba, &count);
        if (result) return result;
        if (!count) return CARD_RESULT_FULL;
        file->extent_left = count;
    }
    *lba = file->extent_lba++;
    --file->extent_left;
    return CARD_RESULT_OK;
}

int card_result_open(struct card_result_file *file, const struct x70_fatfs *volume,
                     const char *path, uint32_t bytes, card_result_write_fn write,
                     void *context, uint8_t scratch[512])
{
    if (!file || !volume || !volume->device || !path || !write || bytes < 1024 || bytes & 511)
        return CARD_RESULT_SIZE;
    *file = (struct card_result_file){ .volume = volume, .write = write, .context = context };
    int result = f_open(&file->cursor, path, FA_READ);
    if (result) return result;
    if (f_size(&file->cursor) != bytes) return CARD_RESULT_SIZE;
    file->sectors = bytes / 512;
    result = next_lba(file, &file->header_lba);
    if (result) return result;
    result = read_sector(file, file->header_lba, scratch);
    if (result) return result;
    if (!fresh(scratch, 0)) return CARD_RESULT_HEADER;
    file->next = 1;
    return CARD_RESULT_OK;
}

int card_result_write_header(struct card_result_file *file, const uint8_t header[512],
                             uint8_t scratch[512])
{
    if (!file->next) return CARD_RESULT_SIZE;
    int result = read_sector(file, file->header_lba, scratch);
    if (result) return result;
    if (file->header_written ? x70_crc32(scratch, 512) != file->header_crc
                             : !fresh(scratch, 0))
        return CARD_RESULT_HEADER;
    result = put(file, file->header_lba, header, scratch);
    if (result) return result;
    file->header_crc = x70_crc32(header, 512);
    file->header_written = 1;
    return CARD_RESULT_OK;
}

int card_result_append(struct card_result_file *file, const uint8_t data[512],
                       uint32_t *index, uint8_t scratch[512])
{
    if (!file->next) return CARD_RESULT_SIZE;
    if (file->next >= file->sectors) return CARD_RESULT_FULL;
    uint32_t lba;
    int result = next_lba(file, &lba);
    if (result) return result;
    result = read_sector(file, lba, scratch);
    if (result) return result;
    if (!fresh(scratch, file->next)) return CARD_RESULT_PATTERN;
    result = put(file, lba, data, scratch);
    if (result) return result;
    if (index) *index = file->next;
    ++file->next;
    return CARD_RESULT_OK;
}
