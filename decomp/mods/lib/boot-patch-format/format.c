#include "fm_boot_patch_format.h"
#include "fm_word_access.h"

static int magic_ok(const uint8_t *bytes)
{
    static const uint8_t expected[8] = {'F', 'M', 'B', 'P', 'A', 'T', 'C', 'H'};
    uint32_t index;
    for (index = 0; index < 8; index++) {
        if (bytes[index] != expected[index])
            return 0;
    }
    return 1;
}

static int within(uint32_t offset, uint32_t length, uint32_t limit)
{
    return offset <= limit && length <= limit - offset;
}

static int table_ok(uint32_t offset, uint32_t count, uint32_t entry_size,
                    uint32_t limit, uint32_t minimum)
{
    if (offset < minimum || (offset & 3u) || offset > limit)
        return 0;
    return count <= (limit - offset) / entry_size;
}

static uint32_t crc_byte(const FM_PatchCrcTable *table, uint32_t value, uint8_t byte)
{
    return table->slices[0][(value ^ byte) & 0xFFu] ^ (value >> 8);
}

void FM_BootFormat_start(FM_PatchCrcTable *table, struct fm_boot_patch_crc *crc)
{
    uint32_t index;
    if (!table->slices[0][1]) {
        for (index = 0; index < 256u; index++) {
            uint32_t value = index;
            uint32_t bit;
            for (bit = 0; bit < 8; bit++)
                value = (value >> 1) ^ (0xEDB88320u & (0u - (value & 1u)));
            table->slices[0][index] = value;
        }
        for (index = 0; index < 256u; index++) {
            uint32_t value = table->slices[0][index];
            uint32_t slice;
            for (slice = 1; slice < 4u; slice++) {
                value = crc_byte(table, value, 0);
                table->slices[slice][index] = value;
            }
        }
    }
    crc->length = 0;
    crc->value = 0xFFFFFFFFu;
}

static uint32_t crc_feed_bytes(const FM_PatchCrcTable *table, uint32_t value, const uint8_t *bytes, uint32_t length)
{
    uint32_t index = 0;
    while (index < length && ((uintptr_t)(bytes + index) & 3u)) {
        value = crc_byte(table, value, bytes[index]);
        index++;
    }
    for (; length - index >= 4u; index += 4u) {
        uint32_t word = *(const FM_PatchWord *)(bytes + index);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        word = __builtin_bswap32(word);
#endif
        word ^= value;
        value = table->slices[3][word & 0xFFu] ^
                table->slices[2][(word >> 8) & 0xFFu] ^
                table->slices[1][(word >> 16) & 0xFFu] ^
                table->slices[0][word >> 24];
    }
    for (; index < length; index++)
        value = crc_byte(table, value, bytes[index]);
    return value;
}

void FM_BootFormat_feed(const FM_PatchCrcTable *table, struct fm_boot_patch_crc *crc, const void *data,
                            uint32_t length)
{
    uint32_t skip = 0;
    if (crc->length < FM_BOOT_PATCH_HEADER_SIZE) {
        skip = FM_BOOT_PATCH_HEADER_SIZE - crc->length;
        if (skip > length)
            skip = length;
    }
    if (skip < length)
        crc->value = crc_feed_bytes(table, crc->value, (const uint8_t *)data + skip, length - skip);
    crc->length += length;
}

uint32_t FM_BootFormat_bytes(FM_PatchCrcTable *table, const void *data, uint32_t length)
{
    struct fm_boot_patch_crc crc;
    FM_BootFormat_start(table, &crc);
    return crc_feed_bytes(table, crc.value, data, length) ^ 0xffffffffu;
}

/* Record what a refusal compared, for the caller's boot log. */
static int32_t refuse(struct fm_boot_patch *patch, int32_t error, uint32_t field,
                      uint32_t expected, uint32_t found)
{
    patch->error_field = field;
    patch->error_expected = expected;
    patch->error_found = found;
    return error;
}

int32_t FM_BootFormat_parse(FM_PatchCrcTable *table, const void *file, uint32_t size,
                            const char *firmware_id,
                            const struct fm_boot_patch_crc *crc,
                            struct fm_boot_patch *patch)
{
    const uint8_t *bytes = (const uint8_t *)file;
    const uint8_t *resident;
    uint32_t header_size;
    uint32_t file_size;
    uint32_t minor;
    uint32_t check_offset;
    uint32_t check_count;
    uint32_t immediate_offset;
    uint32_t immediate_count;
    uint32_t resident_offset;
    uint32_t resident_size;
    FM_PatchLocation32 resident_address;
    uint32_t blob_offset;
    uint32_t blob_size;
    uint32_t group_count;
    uint32_t group_offset;
    uint32_t run_offset;
    uint32_t run_count;
    uint32_t resident_blob_offset;
    uint32_t apply_entry;
    uint32_t resident_blob_size;
    uint32_t stored_size;
    uint32_t literal_size;
    uint32_t packed;
    uint32_t bitmap_offset;
    uint32_t bitmap_size;
    uint32_t next_run;
    uint32_t index;
    uint32_t id_length;
    uint8_t expected_id[FM_BOOT_PATCH_FIRMWARE_ID_SIZE];

    if (!file || !patch || !firmware_id)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    patch->error_field = FM_BOOT_PATCH_FIELD_NONE;
    patch->error_expected = 0;
    patch->error_found = 0;
    patch->error_address = 0;
    patch->error_offset = 0;
    patch->error_length = 0;
    if (size < FM_BOOT_PATCH_HEADER_SIZE)
        return refuse(patch, FM_BOOT_PATCH_ERROR_SIZE, FM_BOOT_PATCH_FIELD_HEADER_SIZE,
                      FM_BOOT_PATCH_HEADER_SIZE, size);
    if (!magic_ok(bytes))
        return refuse(patch, FM_BOOT_PATCH_ERROR_MAGIC, FM_BOOT_PATCH_FIELD_MAGIC, 0, 0);

    header_size = FM_readLe32(bytes + 0x0C);
    file_size = FM_readLe32(bytes + 0x10);
    minor = FM_readLe16(bytes + 0x0A);
    if (header_size != FM_BOOT_PATCH_HEADER_SIZE)
        return refuse(patch, FM_BOOT_PATCH_ERROR_SIZE, FM_BOOT_PATCH_FIELD_HEADER_SIZE,
                      FM_BOOT_PATCH_HEADER_SIZE, header_size);
    if (file_size != size)
        return refuse(patch, FM_BOOT_PATCH_ERROR_SIZE, FM_BOOT_PATCH_FIELD_FILE_SIZE,
                      file_size, size);
    {
        struct fm_boot_patch_crc whole;
        uint32_t computed;
        if (crc && crc->length <= file_size) {
            whole = *crc;
        } else {
            FM_BootFormat_start(table, &whole);
        }
        FM_BootFormat_feed(table, &whole, bytes + whole.length,
                               file_size - whole.length);
        computed = whole.value ^ 0xFFFFFFFFu;
        if (computed != FM_readLe32(bytes + 0x14))
            return refuse(patch, FM_BOOT_PATCH_ERROR_CRC, FM_BOOT_PATCH_FIELD_CRC,
                          FM_readLe32(bytes + 0x14), computed);
    }
    if (FM_readLe16(bytes + 0x08) != 2u)
        return refuse(patch, FM_BOOT_PATCH_ERROR_VERSION,
                      FM_BOOT_PATCH_FIELD_FORMAT_MAJOR, 2u, FM_readLe16(bytes + 0x08));
    if (FM_readLe16(bytes + 0x18) != 1u)
        return refuse(patch, FM_BOOT_PATCH_ERROR_ISA, FM_BOOT_PATCH_FIELD_ISA,
                      1u, FM_readLe16(bytes + 0x18));
    /* A later minor may add reserved fields or ignorable flags. Version 2.0
     * knows one flag; without it the packed-resident fields are zero too. */
    packed = FM_readLe16(bytes + 0x1A) & FM_BOOT_PATCH_FLAG_RESIDENT_PACKED;
    if (minor == 0u) {
        if (FM_readLe16(bytes + 0x1A) & ~FM_BOOT_PATCH_FLAG_RESIDENT_PACKED)
            return refuse(patch, FM_BOOT_PATCH_ERROR_FLAGS, FM_BOOT_PATCH_FIELD_FLAGS,
                          0u, FM_readLe16(bytes + 0x1A));
        for (index = packed ? 0x6Cu : 0x64u; index < FM_BOOT_PATCH_HEADER_SIZE; index++) {
            if (bytes[index] != 0u)
                return refuse(patch, FM_BOOT_PATCH_ERROR_FLAGS,
                              FM_BOOT_PATCH_FIELD_FLAGS, 0u, bytes[index]);
        }
    }

    id_length = 0;
    while (firmware_id[id_length] != '\0' &&
           id_length < FM_BOOT_PATCH_FIRMWARE_ID_SIZE)
        id_length++;
    if (id_length == 0 || id_length >= FM_BOOT_PATCH_FIRMWARE_ID_SIZE)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    for (index = 0; index < FM_BOOT_PATCH_FIRMWARE_ID_SIZE; index++)
        expected_id[index] = 0;
    for (index = 0; index < id_length; index++)
        expected_id[index] = (uint8_t)firmware_id[index];
    for (index = 0; index < FM_BOOT_PATCH_FIRMWARE_ID_SIZE; index++) {
        if (bytes[0x1C + index] != expected_id[index]) {
            uint32_t at;
            for (at = 0; at < 4u; at++) {
                uint32_t position = index + at;
                uint32_t found = position < FM_BOOT_PATCH_FIRMWARE_ID_SIZE
                    ? bytes[0x1C + position] : 0u;
                uint32_t want = position < FM_BOOT_PATCH_FIRMWARE_ID_SIZE
                    ? expected_id[position] : 0u;
                patch->error_expected |= want << (8u * at);
                patch->error_found |= found << (8u * at);
            }
            return refuse(patch, FM_BOOT_PATCH_ERROR_FIRMWARE,
                          FM_BOOT_PATCH_FIELD_FIRMWARE_ID, patch->error_expected,
                          patch->error_found);
        }
    }

    check_offset = FM_readLe32(bytes + 0x34);
    check_count = FM_readLe32(bytes + 0x38);
    immediate_offset = FM_readLe32(bytes + 0x3C);
    immediate_count = FM_readLe32(bytes + 0x40);
    resident_offset = FM_readLe32(bytes + 0x44);
    resident_size = FM_readLe32(bytes + 0x48);
    resident_address = FM_readLe32(bytes + 0x4C);
    blob_offset = FM_readLe32(bytes + 0x50);
    blob_size = FM_readLe32(bytes + 0x54);

    if (!table_ok(check_offset, check_count, FM_FORMAT_CHECK_ENTRY_SIZE, file_size,
                  FM_BOOT_PATCH_HEADER_SIZE))
        return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                      file_size, check_offset);
    if (!table_ok(immediate_offset, immediate_count, FM_FORMAT_RUN_ENTRY_SIZE, file_size,
                  FM_BOOT_PATCH_HEADER_SIZE))
        return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                      file_size, immediate_offset);
    if (blob_offset < FM_BOOT_PATCH_HEADER_SIZE ||
        !within(blob_offset, blob_size, file_size))
        return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                      file_size, blob_offset);

    for (index = 0; index < check_count; index++) {
        const uint8_t *entry = bytes + check_offset + index * FM_FORMAT_CHECK_ENTRY_SIZE;
        if (!within(FM_readLe32(entry + 8), FM_readLe32(entry + 4), blob_size))
            return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                          blob_size, FM_readLe32(entry + 8));
    }
    for (index = 0; index < immediate_count; index++) {
        const uint8_t *entry = bytes + immediate_offset + index * FM_FORMAT_RUN_ENTRY_SIZE;
        uint32_t length = FM_readLe32(entry + 4);
        if (minor == 0u && (FM_readLe32(entry + 16) & ~(FM_BOOT_PATCH_RUN_EXECUTABLE |
                                                    FM_BOOT_PATCH_RUN_OLD_CRC32 |
                                                    FM_BOOT_PATCH_RUN_UNCHECKED |
                                                    FM_BOOT_PATCH_RUN_ZERO)) != 0u)
            return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                          0u, FM_readLe32(entry + 16));
        if ((FM_readLe32(entry + 16) & FM_BOOT_PATCH_RUN_ZERO) &&
            !(FM_readLe32(entry + 16) & FM_BOOT_PATCH_RUN_UNCHECKED))
            return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                          FM_BOOT_PATCH_RUN_UNCHECKED, FM_readLe32(entry + 16));
        if (!(FM_readLe32(entry + 16) & FM_BOOT_PATCH_RUN_ZERO) &&
            (!within(FM_readLe32(entry + 8), length, blob_size) ||
             !within(FM_readLe32(entry + 12), length, blob_size)))
            return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_TABLE,
                          blob_size, FM_readLe32(entry + 8));
    }

    /* A packed resident part stores its head as is and its blob packed; the
     * tables read below all lie in the head. */
    stored_size = packed ? FM_readLe32(bytes + 0x64) : resident_size;
    literal_size = packed ? FM_readLe32(bytes + 0x68) : 0u;
    if (resident_offset < FM_BOOT_PATCH_HEADER_SIZE ||
        (resident_offset & 3u) || resident_size < FM_FORMAT_RESIDENT_HEADER_SIZE ||
        stored_size < FM_FORMAT_RESIDENT_HEADER_SIZE ||
        !within(resident_offset, stored_size, file_size) ||
        ((resident_size | literal_size) & 3u))
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, file_size, resident_offset);
    if (resident_address & 3u)
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, 0u, resident_address);

    resident = bytes + resident_offset;
    if (FM_readLe32(resident) != 0x52424D46u)
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, 0x52424D46u, FM_readLe32(resident));
    group_count = FM_readLe32(resident + 0x04);
    group_offset = FM_readLe32(resident + 0x08);
    run_offset = FM_readLe32(resident + 0x0C);
    run_count = FM_readLe32(resident + 0x10);
    resident_blob_offset = FM_readLe32(resident + 0x14);
    apply_entry = FM_readLe32(resident + 0x18);
    if (FM_readLe32(resident + 0x1C) != 0u)
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, 0u, FM_readLe32(resident + 0x1C));
    if (apply_entry < FM_FORMAT_RESIDENT_HEADER_SIZE || apply_entry >= resident_size ||
        (apply_entry & 3u))
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, FM_FORMAT_RESIDENT_HEADER_SIZE,
                      apply_entry);
    if (resident_blob_offset < FM_FORMAT_RESIDENT_HEADER_SIZE ||
        resident_blob_offset > resident_size ||
        (packed && (resident_blob_offset > stored_size ||
                    literal_size > stored_size - resident_blob_offset)))
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, FM_FORMAT_RESIDENT_HEADER_SIZE,
                      resident_blob_offset);
    if (!table_ok(group_offset, group_count, FM_FORMAT_GROUP_ENTRY_SIZE, resident_size,
                  FM_FORMAT_RESIDENT_HEADER_SIZE))
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, resident_size, group_offset);
    if (!table_ok(run_offset, run_count, FM_FORMAT_RUN_ENTRY_SIZE, resident_size,
                  FM_FORMAT_RESIDENT_HEADER_SIZE))
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, resident_size, run_offset);

    bitmap_offset = run_offset + run_count * FM_FORMAT_RUN_ENTRY_SIZE;
    bitmap_size = run_count / 8u + (run_count % 8u != 0u);
    if (group_offset + group_count * FM_FORMAT_GROUP_ENTRY_SIZE > run_offset ||
        bitmap_offset > resident_blob_offset ||
        bitmap_size > resident_blob_offset - bitmap_offset)
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, resident_blob_offset,
                      bitmap_offset);
    for (index = 0; index < bitmap_size; index++) {
        if (resident[bitmap_offset + index] != 0u)
            return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                          FM_BOOT_PATCH_FIELD_RESIDENT, 0u,
                          resident[bitmap_offset + index]);
    }
    resident_blob_size = resident_size - resident_blob_offset;
    next_run = 0;
    for (index = 0; index < group_count; index++) {
        const uint8_t *entry = resident + group_offset + index * FM_FORMAT_GROUP_ENTRY_SIZE;
        uint32_t first_run = FM_readLe32(entry);
        uint32_t group_runs = FM_readLe32(entry + 4);
        if (first_run != next_run || first_run > run_count || group_runs > run_count - first_run)
            return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                          FM_BOOT_PATCH_FIELD_RESIDENT, next_run, first_run);
        next_run += group_runs;
    }
    if (next_run != run_count)
        return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                      FM_BOOT_PATCH_FIELD_RESIDENT, run_count, next_run);
    for (index = 0; index < run_count; index++) {
        const uint8_t *entry = resident + run_offset + index * FM_FORMAT_RUN_ENTRY_SIZE;
        uint32_t length = FM_readLe32(entry + 4);
        if (minor == 0u && (FM_readLe32(entry + 16) & ~(FM_BOOT_PATCH_RUN_EXECUTABLE |
                                                    FM_BOOT_PATCH_RUN_OLD_CRC32 |
                                                    FM_BOOT_PATCH_RUN_UNCHECKED |
                                                    FM_BOOT_PATCH_RUN_CALL)) != 0u)
            return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                          FM_BOOT_PATCH_FIELD_RESIDENT, 0u, FM_readLe32(entry + 16));
        if (!within(FM_readLe32(entry + 8), length, resident_blob_size) ||
            !within(FM_readLe32(entry + 12), length, resident_blob_size))
            return refuse(patch, FM_BOOT_PATCH_ERROR_RESIDENT,
                          FM_BOOT_PATCH_FIELD_RESIDENT, resident_blob_size,
                          FM_readLe32(entry + 8));
    }

    patch->file = bytes;
    patch->file_size = file_size;
    patch->format_major = FM_readLe16(bytes + 0x08);
    patch->format_minor = minor;
    patch->check_offset = check_offset;
    patch->check_count = check_count;
    patch->immediate_offset = immediate_offset;
    patch->immediate_count = immediate_count;
    patch->resident_offset = resident_offset;
    patch->resident_size = resident_size;
    patch->resident_stored_size = stored_size;
    patch->resident_head_size = packed ? resident_blob_offset : resident_size;
    patch->resident_literal_size = literal_size;
    patch->resident_address = resident_address;
    patch->group_count = group_count;
    patch->run_count = run_count;
    patch->blob_offset = blob_offset;
    patch->blob_size = blob_size;
    patch->boot_files_offset = 0;
    patch->boot_files_size = 0;
    patch->boot_files_address = 0;
    {
        uint32_t files_offset = FM_readLe32(bytes + 0x58);
        uint32_t files_size = FM_readLe32(bytes + 0x5C);
        FM_PatchLocation32 files_address = FM_readLe32(bytes + 0x60);
        if (files_size == 0u ? files_offset != 0u || files_address != 0u
                : files_offset < FM_BOOT_PATCH_HEADER_SIZE || (files_offset & 3u) ||
                  (files_address & 3u) || !within(files_offset, files_size, file_size) ||
                  files_address - resident_address < resident_size)
            return refuse(patch, FM_BOOT_PATCH_ERROR_TABLE, FM_BOOT_PATCH_FIELD_BOOT_FILES,
                          files_size, files_address);
        patch->boot_files_offset = files_offset;
        patch->boot_files_size = files_size;
        patch->boot_files_address = files_address;
    }
    return FM_BOOT_PATCH_OK;
}

int32_t FM_BootFormat_verify(struct fm_boot_patch *patch, FM_PatchRead read)
{
    const uint8_t *blob;
    uint32_t index;
    if (!patch || !patch->file)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    blob = patch->file + patch->blob_offset;
    for (index = 0; index < patch->check_count; index++) {
        const uint8_t *entry = patch->file + patch->check_offset +
                               index * FM_FORMAT_CHECK_ENTRY_SIZE;
        FM_PatchLocation32 address = FM_readLe32(entry);
        uint32_t length = FM_readLe32(entry + 4);
        uint32_t data_offset = FM_readLe32(entry + 8);
        const uint8_t *memory = (const uint8_t *)read(address, length);
        uint32_t byte;
        if (!memory && length != 0u) {
            patch->error_address = address;
            patch->error_length = length;
            return refuse(patch, FM_BOOT_PATCH_ERROR_MEMORY,
                          FM_BOOT_PATCH_FIELD_MEMORY, 0u, 0u);
        }
        for (byte = 0; byte < length; byte++) {
            if (memory[byte] != blob[data_offset + byte]) {
                uint32_t at;
                uint32_t expected = 0;
                uint32_t found = 0;
                for (at = 0; at < 4u; at++) {
                    uint32_t position = byte + at;
                    uint32_t want = position < length ? blob[data_offset + position] : 0u;
                    uint32_t got = position < length ? memory[position] : 0u;
                    expected |= want << (8u * at);
                    found |= got << (8u * at);
                }
                patch->error_address = address;
                patch->error_offset = byte;
                patch->error_length = length;
                return refuse(patch, FM_BOOT_PATCH_ERROR_CHECK,
                              FM_BOOT_PATCH_FIELD_CHECK, expected, found);
            }
        }
    }
    return FM_BOOT_PATCH_OK;
}

/* Decodes a packed resident blob (tools/boot_patch/word_lz.py): the literal
 * words, then the control bytes. Every copy is a whole aligned word. In place,
 * the output starts at or below the literals and never passes the next
 * unread one, so it never overwrites input it has yet to read. */
int32_t FM_BootFormat_unpack(FM_PatchWord *out, uint32_t out_words,
                            const FM_PatchWord *literal, uint32_t literal_words,
                            const uint8_t *control, uint32_t control_size)
{
    FM_PatchWord *end = out + out_words;
    const FM_PatchWord *literal_end = literal + literal_words;
    const uint8_t *control_end = control + control_size;
    int in_place = (uintptr_t)out < (uintptr_t)control_end &&
                   (uintptr_t)literal < (uintptr_t)end;

    if (in_place && (uintptr_t)out > (uintptr_t)literal)
        return FM_BOOT_PATCH_ERROR_RESIDENT;
    while (control < control_end) {
        uint32_t token = *control++;
        uint32_t count = token >> 4;
        uint32_t distance;
        uint32_t more;
        if (count == 15u) {
            do {
                if (control >= control_end)
                    return FM_BOOT_PATCH_ERROR_RESIDENT;
                more = *control++;
                count += more;
            } while (more == 255u);
        }
        if (count > (uint32_t)(literal_end - literal) || count > (uint32_t)(end - out))
            return FM_BOOT_PATCH_ERROR_RESIDENT;
        while (count >= 4u) {
            out[0] = literal[0]; out[1] = literal[1];
            out[2] = literal[2]; out[3] = literal[3];
            out += 4; literal += 4; count -= 4u;
        }
        while (count--)
            *out++ = *literal++;
        count = token & 15u;
        if (!count)
            continue;
        if ((uint32_t)(control_end - control) < 2u)
            return FM_BOOT_PATCH_ERROR_RESIDENT;
        distance = ((uint32_t)control[0] | ((uint32_t)control[1] << 8)) + 1u;
        control += 2;
        if (count == 15u) {
            do {
                if (control >= control_end)
                    return FM_BOOT_PATCH_ERROR_RESIDENT;
                more = *control++;
                count += more;
            } while (more == 255u);
        }
        count += 1u;
        if (distance > (uint32_t)(out - (end - out_words)) || count > (uint32_t)(end - out) ||
            (in_place && (uintptr_t)(out + count) > (uintptr_t)literal))
            return FM_BOOT_PATCH_ERROR_RESIDENT;
        {
            /* A match may read words it has just written. */
            const FM_PatchWord *from = out - distance;
            while (count >= 4u) {
                uint32_t a = from[0], b, c, d;
                out[0] = a; b = from[1]; out[1] = b;
                c = from[2]; out[2] = c; d = from[3]; out[3] = d;
                out += 4; from += 4; count -= 4u;
            }
            while (count--)
                *out++ = *from++;
        }
    }
    return out == end && literal == literal_end ? FM_BOOT_PATCH_OK
                                                : FM_BOOT_PATCH_ERROR_RESIDENT;
}
