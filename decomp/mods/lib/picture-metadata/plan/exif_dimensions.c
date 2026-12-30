#include "include/fm_exif_dimensions.h"

static unsigned int read16(const unsigned char *p)
{
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

static unsigned int read32(const unsigned char *p)
{
    return read16(p) | read16(p + 2) << 16;
}

static unsigned int ifd_count(const unsigned char *tiff, unsigned int size,
                              unsigned int offset)
{
    unsigned int count;
    if (offset > size || size - offset < 2) return 0;
    count = read16(tiff + offset);
    return count <= (size - offset - 2) / 12 ? count : 0;
}

static int dimension_matches(const unsigned char *entry, unsigned int stock)
{
    unsigned int type = read16(entry + 2);
    if (read32(entry + 4) != 1) return 0;
    return (type == 3 && read16(entry + 8) == stock) ||
        (type == 4 && read32(entry + 8) == stock);
}

static void write_dimension(unsigned char *entry, unsigned int value)
{
    entry[8] = (unsigned char)value;
    entry[9] = (unsigned char)(value >> 8);
    if (read16(entry + 2) == 4) {
        entry[10] = (unsigned char)(value >> 16);
        entry[11] = (unsigned char)(value >> 24);
    }
}

struct exif_entries {
    unsigned char *width, *height, *makernote;
    unsigned int makernote_size;
};

/* The dimension and MakerNote entries of the Exif APP1 file at `file`, of
 * which `available` bytes are readable. */
static int exif_entries(unsigned char *file, unsigned int available, struct exif_entries *out)
{
    unsigned int app1_length, tiff_size, ifd0, exif_ifd = 0, count, i;
    unsigned char *tiff;
    *out = (struct exif_entries){0, 0, 0, 0};
    if (available < 20) return 0;
    app1_length = (unsigned int)file[4] << 8 | file[5];
    if (app1_length < 8 || app1_length + 4 > available) return 0;
    tiff = file + 12;
    tiff_size = app1_length - 8;
    if (tiff_size < 8 || tiff[0] != 'I' || tiff[1] != 'I' || read16(tiff + 2) != 42)
        return 0;
    ifd0 = read32(tiff + 4);
    count = ifd_count(tiff, tiff_size, ifd0);
    for (i = 0; i < count; ++i) {
        unsigned char *entry = tiff + ifd0 + 2 + 12 * i;
        if (read16(entry) == 0x8769 && read16(entry + 2) == 4 &&
            read32(entry + 4) == 1)
            exif_ifd = read32(entry + 8);
    }
    count = exif_ifd ? ifd_count(tiff, tiff_size, exif_ifd) : 0;
    for (i = 0; i < count; ++i) {
        unsigned char *entry = tiff + exif_ifd + 2 + 12 * i;
        if (read16(entry) == 0xa002) out->width = entry;
        if (read16(entry) == 0xa003) out->height = entry;
        if (read16(entry) == 0x927c) {
            unsigned int size = read32(entry + 4), at = read32(entry + 8);
            if (at < tiff_size && size <= tiff_size - at) {
                out->makernote = tiff + at;
                out->makernote_size = size;
            }
        }
    }
    return 1;
}

unsigned int FM_PictureMetadata_editDimensions(unsigned char *file, unsigned int available,
    unsigned int stock_width, unsigned int stock_height,
    unsigned int width, unsigned int height)
{
    struct exif_entries entries;
    if (!exif_entries(file, available, &entries) || !entries.width || !entries.height ||
        !dimension_matches(entries.width, stock_width) ||
        !dimension_matches(entries.height, stock_height)) return 0;
    write_dimension(entries.width, width);
    write_dimension(entries.height, height);
    return 2;
}

int FM_PictureMetadata_editFocusPixel(unsigned char *file, unsigned int available, int dx, int dy,
    unsigned int width, unsigned int height)
{
    struct exif_entries entries;
    unsigned char *note;
    unsigned int ifd, count, i;
    if (!exif_entries(file, available, &entries) || !entries.makernote ||
        entries.makernote_size < 12) return 0;
    note = entries.makernote;
    if (read32(note) != 0x494a5546u || read32(note + 4) != 0x4d4c4946u) return 0; /* FUJIFILM */
    ifd = read32(note + 8);
    count = ifd_count(note, entries.makernote_size, ifd);
    for (i = 0; i < count; ++i) {
        unsigned char *entry = note + ifd + 2 + 12 * i;
        if (read16(entry) != 0x1023 || read16(entry + 2) != 3 || read32(entry + 4) != 2) continue;
        int x = (int)read16(entry + 8) + dx, y = (int)read16(entry + 10) + dy;
        /* A point the crop cut off: outside the picture, so no box is drawn. */
        if (x < 0 || y < 0 || x > (int)width || y > (int)height) x = y = 0xffff;
        entry[8] = (unsigned char)x;
        entry[9] = (unsigned char)(x >> 8);
        entry[10] = (unsigned char)y;
        entry[11] = (unsigned char)(y >> 8);
        return 1;
    }
    return 0;
}
