/* Stock X70 preview JPEGs record DigitalZoom only. Modern bodies also put the
 * crop in the FujiFilm MakerNote, which is what a RAW reader uses to crop the
 * preview it opens from a RAF. This file rewrites that MakerNote; it has no
 * firmware dependency so the host checks can drive it directly. */
#include "fm_crop_jpeg.h"
#include "fm_crop_tiff.h"

#define MAKERNOTE_BASE 12
#define MAX_ENTRIES 80

struct entry {
    unsigned short tag, type;
    unsigned int count, value, old_value;
    unsigned char kind; /* 0 old, 1 crop top-left, 2 crop size */
};

static unsigned char scratch[1024];

static void put_le16(unsigned char *value, unsigned int number)
{ value[0] = number; value[1] = number >> 8; }
static unsigned int type_size(unsigned int type)
{
    switch (type) {
    case 3: case 8: return 2;
    case 4: case 9: case 11: return 4;
    case 5: case 10: case 12: return 8;
    default: return 1;
    }
}

static unsigned char *jpeg_exif(unsigned char *jpeg, unsigned int size, unsigned int *tiff_size)
{
    unsigned int at = 2, marker, length;
    if (size < 4 || jpeg[0] != 0xff || jpeg[1] != 0xd8) return 0;
    while (at + 4 <= size) {
        if (jpeg[at] != 0xff) return 0;
        marker = jpeg[at + 1];
        if (marker == 0xd8 || marker == 0x01 || (marker >= 0xd0 && marker <= 0xd7)) {
            at += 2;
            continue;
        }
        if (marker == 0xd9 || marker == 0xda) return 0;
        length = ((unsigned int)jpeg[at + 2] << 8) | jpeg[at + 3];
        if (length < 2 || at + 2 + length > size) return 0;
        if (marker == 0xe1 && length >= 8 && jpeg[at + 4] == 'E' && jpeg[at + 5] == 'x' &&
            jpeg[at + 6] == 'i' && jpeg[at + 7] == 'f' && jpeg[at + 8] == 0 && jpeg[at + 9] == 0) {
            *tiff_size = length - 8;
            return jpeg + at + 10;
        }
        at += 2 + length;
    }
    return 0;
}

static int jpeg_dimensions(unsigned char *jpeg, unsigned int size,
                           unsigned int *width, unsigned int *height)
{
    unsigned int at = 2, marker, length;
    while (at + 4 <= size) {
        if (jpeg[at] != 0xff) return 0;
        marker = jpeg[at + 1];
        if (marker == 0xd8 || marker == 0x01 || (marker >= 0xd0 && marker <= 0xd7)) {
            at += 2;
            continue;
        }
        if (marker == 0xd9 || marker == 0xda) return 0;
        length = ((unsigned int)jpeg[at + 2] << 8) | jpeg[at + 3];
        if (length < 2 || at + 2 + length > size) return 0;
        if ((marker >= 0xc0 && marker <= 0xc3) || (marker >= 0xc5 && marker <= 0xc7) ||
            (marker >= 0xc9 && marker <= 0xcb) || (marker >= 0xcd && marker <= 0xcf)) {
            if (length < 7) return 0;
            *height = ((unsigned int)jpeg[at + 5] << 8) | jpeg[at + 6];
            *width = ((unsigned int)jpeg[at + 7] << 8) | jpeg[at + 8];
            return *width && *height;
        }
        at += 2 + length;
    }
    return 0;
}

/* The note keeps its size: the four crop fields take room that the stock
 * 0x1430 padding block already reserves, and entries stay in tag order. */
static int patch_makernote(unsigned char *note, unsigned int note_size,
                           unsigned int left, unsigned int top,
                           unsigned int width, unsigned int height, int digital_zoom, int raw)
{
    struct entry entries[MAX_ENTRIES], temporary;
    unsigned int count, index, used = 0, need = 0, data_start, cursor, room, size;
    if (note_size < 16 || note_size > sizeof scratch || note[0] != 'F' || note[1] != 'U' ||
        note[2] != 'J' || note[3] != 'I' || note[4] != 'F' || note[5] != 'I' ||
        note[6] != 'L' || note[7] != 'M' || FM_CropTiff_read32(note + 8) != MAKERNOTE_BASE) return 0;
    count = FM_CropTiff_read16(note + MAKERNOTE_BASE);
    if (count > MAX_ENTRIES - 4 || MAKERNOTE_BASE + 2 + count * 12 + 4 > note_size) return 0;
    for (index = 0; index < count; ++index) {
        unsigned char *row = note + MAKERNOTE_BASE + 2 + index * 12;
        unsigned short tag = FM_CropTiff_read16(row);
        if (tag == 0x104d || tag == 0x1051 || tag == 0x1052 || tag == 0x1053) continue;
        entries[used].tag = tag;
        entries[used].type = FM_CropTiff_read16(row + 2);
        entries[used].count = FM_CropTiff_read32(row + 4);
        entries[used].value = FM_CropTiff_read32(row + 8);
        entries[used].old_value = entries[used].value;
        entries[used].kind = 0;
        ++used;
    }
    entries[used].tag = 0x104d; entries[used].type = 3; entries[used].count = 1;
    entries[used].value = digital_zoom ? 8 : 0; entries[used].old_value = 0; entries[used].kind = 0; ++used;
    entries[used].tag = 0x1051; entries[used].type = 1; entries[used].count = 1;
    entries[used].value = raw ? 1 : 0; entries[used].old_value = 0; entries[used].kind = 0; ++used;
    entries[used].tag = 0x1052; entries[used].type = 4; entries[used].count = 2;
    entries[used].value = 0; entries[used].old_value = 0; entries[used].kind = 1; ++used;
    entries[used].tag = 0x1053; entries[used].type = 4; entries[used].count = 2;
    entries[used].value = 0; entries[used].old_value = 0; entries[used].kind = 2; ++used;
    for (index = 1; index < used; ++index) {
        unsigned int at = index;
        temporary = entries[index];
        while (at && entries[at - 1].tag > temporary.tag) {
            entries[at] = entries[at - 1];
            --at;
        }
        entries[at] = temporary;
    }
    for (index = 0; index < used; ++index) {
        size = type_size(entries[index].type) * entries[index].count;
        if (size > 4 && entries[index].tag != 0x1430) need += size;
    }
    need += 16;
    data_start = MAKERNOTE_BASE + 2 + used * 12 + 4;
    if (data_start + need > note_size) return 0;
    room = note_size - data_start - need;
    for (index = 0; index < used; ++index) {
        if (entries[index].tag != 0x1430) continue;
        size = type_size(entries[index].type) * entries[index].count;
        if (room > size) room = size;
        entries[index].count = room / type_size(entries[index].type);
        break;
    }
    for (index = 0; index < note_size; ++index) scratch[index] = 0;
    for (index = 0; index < MAKERNOTE_BASE; ++index) scratch[index] = note[index];
    put_le16(scratch + MAKERNOTE_BASE, used);
    cursor = data_start;
    for (index = 0; index < used; ++index) {
        unsigned char *row = scratch + MAKERNOTE_BASE + 2 + index * 12;
        size = type_size(entries[index].type) * entries[index].count;
        put_le16(row, entries[index].tag);
        put_le16(row + 2, entries[index].type);
        FM_CropTiff_write32(row + 4, entries[index].count);
        if (size <= 4) {
            FM_CropTiff_write32(row + 8, entries[index].value);
            continue;
        }
        FM_CropTiff_write32(row + 8, cursor);
        if (entries[index].kind == 1) {
            FM_CropTiff_write32(scratch + cursor, left);
            FM_CropTiff_write32(scratch + cursor + 4, top);
        } else if (entries[index].kind == 2) {
            FM_CropTiff_write32(scratch + cursor, width);
            FM_CropTiff_write32(scratch + cursor + 4, height);
        } else {
            if (entries[index].old_value > note_size ||
                size > note_size - entries[index].old_value) return 0;
            for (count = 0; count < size; ++count)
                scratch[cursor + count] = note[entries[index].old_value + count];
        }
        cursor += size;
    }
    FM_CropTiff_write32(scratch + MAKERNOTE_BASE + 2 + used * 12, 0);
    for (index = 0; index < note_size; ++index) note[index] = scratch[index];
    return 1;
}

static int write_tiff(unsigned char *tiff, unsigned int tiff_size, unsigned int width, unsigned int height,
                      const struct FM_crop_rectangle *crop, int digital_zoom, int raw)
{
    unsigned char *row, *note, *dimension;
    unsigned int exif, note_offset, note_size, crop_width, crop_height, left, top;
    if (!crop || !crop->width || !crop->height || crop->left >= crop->right ||
        crop->top >= crop->bottom || crop->right > crop->width || crop->bottom > crop->height ||
        (crop->right - crop->left == crop->width && crop->bottom - crop->top == crop->height)) return 0;
    if (tiff_size < 8 || tiff[0] != 'I' || tiff[1] != 'I' || tiff[2] != 42 || tiff[3] != 0) return 0;
    row = FM_CropTiff_entry(tiff, tiff_size, FM_CropTiff_read32(tiff + 4), 0x8769);
    if (!row) return 0;
    exif = FM_CropTiff_read32(row + 8);
    if (!width || !height) {
        dimension = FM_CropTiff_entry(tiff, tiff_size, exif, 0xa002);
        if (!dimension || FM_CropTiff_read16(dimension + 2) != 4 || FM_CropTiff_read32(dimension + 4) != 1) return 0;
        width = FM_CropTiff_read32(dimension + 8);
        dimension = FM_CropTiff_entry(tiff, tiff_size, exif, 0xa003);
        if (!dimension || FM_CropTiff_read16(dimension + 2) != 4 || FM_CropTiff_read32(dimension + 4) != 1) return 0;
        height = FM_CropTiff_read32(dimension + 8);
    }
    if (!width || !height || width > 65535 || height > 65535) return 0;
    row = FM_CropTiff_entry(tiff, tiff_size, exif, 0x927c);
    if (!row) return 0;
    note_size = FM_CropTiff_read32(row + 4); note_offset = FM_CropTiff_read32(row + 8);
    if (note_offset > tiff_size || note_size > tiff_size - note_offset) return 0;
    note = tiff + note_offset;
    crop_width = (width * (crop->right - crop->left) / crop->width) & ~1u;
    crop_height = (height * (crop->bottom - crop->top) / crop->height) & ~1u;
    if (crop_width < 2 || crop_height < 2 || crop_width > width || crop_height > height) return 0;
    left = (((crop->left + crop->right) * width / crop->width) - crop_width) / 2;
    top = (((crop->top + crop->bottom) * height / crop->height) - crop_height) / 2;
    return patch_makernote(note, note_size, left, top, crop_width, crop_height, digital_zoom, raw);
}

int FM_capture_crop_write_jpeg(unsigned char *jpeg, unsigned int size,
                              const struct FM_crop_rectangle *crop, int digital_zoom, int raw)
{
    unsigned int width, height, tiff_size;
    unsigned char *tiff;
    if (!jpeg_dimensions(jpeg, size, &width, &height)) return 0;
    tiff = jpeg_exif(jpeg, size, &tiff_size);
    return tiff && write_tiff(tiff, tiff_size, width, height, crop, digital_zoom, raw);
}

int FM_capture_crop_write_exif_header(unsigned char *header, unsigned int size,
                                     const struct FM_crop_rectangle *crop, int digital_zoom, int raw)
{
    /* The stock writer patches APP1 length later. The returned header span
     * already bounds the serialized TIFF directories, including MakerNote. */
    unsigned char *tiff = FM_CropTiff_header(header, size);
    return tiff && write_tiff(tiff, size - 12, 0, 0, crop, digital_zoom, raw);
}
