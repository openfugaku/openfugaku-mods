#include "fm_maker_note.h"

static unsigned int read_le16(const unsigned char *data)
{
    return (unsigned int)data[0] | (unsigned int)data[1] << 8;
}

static unsigned int read_le32(const unsigned char *data)
{
    return (unsigned int)data[0] | (unsigned int)data[1] << 8 |
           (unsigned int)data[2] << 16 | (unsigned int)data[3] << 24;
}

static void write_le16(unsigned char *data, unsigned int value)
{
    data[0] = (unsigned char)value;
    data[1] = (unsigned char)(value >> 8);
}

static void write_le32(unsigned char *data, unsigned int value)
{
    data[0] = (unsigned char)value;
    data[1] = (unsigned char)(value >> 8);
    data[2] = (unsigned char)(value >> 16);
    data[3] = (unsigned char)(value >> 24);
}

static unsigned int tiff_type_width(unsigned int type)
{
    switch (type) {
    case 1: case 2: case 6: case 7: return 1;
    case 3: case 8: return 2;
    case 4: case 9: case 11: case 13: return 4;
    case 5: case 10: case 12: return 8;
    default: return 0;
    }
}

static void move_bytes(unsigned char *destination, const unsigned char *source,
                             unsigned int size)
{
    while (size != 0) {
        size--;
        destination[size] = source[size];
    }
}

unsigned int FM_MakerNote_setLong(unsigned char *note, unsigned int size, unsigned int tag, unsigned int value)
{
    unsigned int ifd, count, entries_end, insert_index, insert_at, index;
    if (size < 18 || note[0] != 'F' || note[1] != 'U' || note[2] != 'J' ||
        note[3] != 'I' || note[4] != 'F' || note[5] != 'I' ||
        note[6] != 'L' || note[7] != 'M')
        return size;
    ifd = read_le32(note + 8);
    if (ifd < 12 || ifd > size - 2) return size;
    count = read_le16(note + ifd);
    if (count > (size - ifd - 6) / 12) return size;
    entries_end = ifd + 2 + count * 12;
    if (entries_end + 4 > size) return size;

    insert_index = count;
    for (index = 0; index < count; index++) {
        unsigned char *entry = note + ifd + 2 + index * 12;
        unsigned int entry_tag = read_le16(entry);
        if (entry_tag == tag) {
            if (read_le16(entry + 2) == 4 && read_le32(entry + 4) == 1)
                write_le32(entry + 8, value);
            return size;
        }
        if (entry_tag > tag && insert_index == count) insert_index = index;
    }
    if (size > 65536 - 12 || count == 0xffff) return size;
    insert_at = ifd + 2 + insert_index * 12;

    /* Validate every indirect value before moving bytes so malformed notes
     * remain exactly as the stock writer produced them. */
    for (index = 0; index < count; index++) {
        const unsigned char *entry = note + ifd + 2 + index * 12;
        unsigned int type = read_le16(entry + 2);
        unsigned int value_count = read_le32(entry + 4);
        unsigned int width = tiff_type_width(type);
        unsigned int value_size;
        if (width == 0 || value_count > 65536 / width) return size;
        value_size = value_count * width;
        if (value_size > 4) {
            unsigned int offset = read_le32(entry + 8);
            if (offset > size || value_size > size - offset) return size;
        }
    }

    move_bytes(note + insert_at + 12, note + insert_at, size - insert_at);
    for (index = 0; index < count; index++) {
        unsigned int shifted_index = index < insert_index ? index : index + 1;
        unsigned char *entry = note + ifd + 2 + shifted_index * 12;
        unsigned int type = read_le16(entry + 2);
        unsigned int value_count = read_le32(entry + 4);
        unsigned int value_size = value_count * tiff_type_width(type);
        if (value_size > 4) {
            unsigned int offset = read_le32(entry + 8);
            if (offset >= insert_at)
                write_le32(entry + 8, offset + 12);
        }
    }
    {
        unsigned char *entry = note + insert_at;
        write_le16(entry, tag);
        write_le16(entry + 2, 4);
        write_le32(entry + 4, 1);
        write_le32(entry + 8, value);
    }
    write_le16(note + ifd, count + 1);
    return size + 12;
}
