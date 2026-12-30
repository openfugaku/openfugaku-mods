/* Exif Orientation (0x0112) of the primary and thumbnail IFDs in a JPEG's APP1
 * header. */
#include "include/fm_exif_orientation.h"

static unsigned int read16_order(const unsigned char *p, int big)
{
    return big ? ((unsigned int)p[0] << 8 | p[1]) : ((unsigned int)p[1] << 8 | p[0]);
}

static unsigned int read32_order(const unsigned char *p, int big)
{
    return big ? ((unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 |
                  (unsigned int)p[2] << 8 | p[3])
               : ((unsigned int)p[3] << 24 | (unsigned int)p[2] << 16 |
                  (unsigned int)p[1] << 8 | p[0]);
}

/* APP1 header and its IFD0/IFD1 offsets. */
struct exif_orientation_header {
    unsigned char *tiff;
    unsigned int size;
    unsigned int ifd0, ifd1;
    int big;
};

static int orientation_header_open(unsigned char *file, unsigned int available,
                                   struct exif_orientation_header *out)
{
    unsigned int app1_length, ifd0, count, next;
    unsigned char *tiff;
    if (available < 12) return 0;
    app1_length = (unsigned int)file[4] << 8 | file[5];
    if (app1_length < 8 || app1_length + 4 > available) return 0;
    tiff = file + 12;
    out->size = app1_length - 8;
    if (out->size < 8) return 0;
    if (tiff[0] == 'I' && tiff[1] == 'I' && read16_order(tiff + 2, 0) == 42) out->big = 0;
    else if (tiff[0] == 'M' && tiff[1] == 'M' && read16_order(tiff + 2, 1) == 42) out->big = 1;
    else return 0;
    out->tiff = tiff;
    ifd0 = read32_order(tiff + 4, out->big);
    count = ifd0 <= out->size && out->size - ifd0 >= 2
        ? read16_order(tiff + ifd0, out->big) : 0;
    if (count && count > (out->size - ifd0 - 2) / 12) count = 0;
    out->ifd0 = ifd0;
    out->ifd1 = 0;
    if (count) {
        next = ifd0 + 2 + 12 * count;
        if (next <= out->size && out->size - next >= 4)
            out->ifd1 = read32_order(tiff + next, out->big);
    }
    return 1;
}

static unsigned char *orientation_entry(const struct exif_orientation_header *header,
                                        unsigned int ifd, unsigned int *value)
{
    unsigned int count = ifd <= header->size && header->size - ifd >= 2
        ? read16_order(header->tiff + ifd, header->big) : 0;
    if (!count || count > (header->size - ifd - 2) / 12) return 0;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned char *entry = header->tiff + ifd + 2 + 12 * i;
        if (read16_order(entry, header->big) != 0x0112) continue;
        unsigned int type = read16_order(entry + 2, header->big);
        unsigned int n = read32_order(entry + 4, header->big);
        unsigned int v;
        if (n != 1 || (type != 3 && type != 4)) return 0;
        v = type == 3 ? read16_order(entry + 8, header->big)
                      : read32_order(entry + 8, header->big);
        if (v < 1 || v > 8) return 0;
        if (value) *value = v;
        return entry;
    }
    return 0;
}

static void write_orientation(unsigned char *entry, int big, unsigned int orientation)
{
    unsigned int type = read16_order(entry + 2, big);
    if (big) {
        entry[8] = 0;
        entry[9] = (unsigned char)orientation;
        if (type == 4) { entry[10] = 0; entry[11] = 0; }
    } else {
        entry[8] = (unsigned char)orientation;
        entry[9] = 0;
        if (type == 4) { entry[10] = 0; entry[11] = 0; }
    }
}

unsigned int FM_PictureMetadata_readOrientation(unsigned char *file, unsigned int available,
    unsigned int *ifd1_orientation)
{
    struct exif_orientation_header header;
    unsigned int value = 0, thumbnail = 0;
    if (ifd1_orientation) *ifd1_orientation = 0;
    if (!orientation_header_open(file, available, &header)) return 0;
    (void)orientation_entry(&header, header.ifd0, &value);
    if (header.ifd1) (void)orientation_entry(&header, header.ifd1, &thumbnail);
    if (ifd1_orientation) *ifd1_orientation = thumbnail;
    return value;
}

unsigned int FM_PictureMetadata_editOrientation(unsigned char *file, unsigned int available,
    unsigned int stock_orientation, unsigned int orientation)
{
    struct exif_orientation_header header;
    unsigned int rewritten = 0, value;
    unsigned char *entry;
    if (stock_orientation < 1 || stock_orientation > 8 ||
        orientation < 1 || orientation > 8 || stock_orientation == orientation)
        return 0;
    if (!orientation_header_open(file, available, &header)) return 0;
    entry = orientation_entry(&header, header.ifd0, &value);
    if (entry && value == stock_orientation) {
        write_orientation(entry, header.big, orientation);
        ++rewritten;
    }
    if (header.ifd1) {
        entry = orientation_entry(&header, header.ifd1, &value);
        if (entry && value == stock_orientation) {
            write_orientation(entry, header.big, orientation);
            ++rewritten;
        }
    }
    return rewritten;
}
