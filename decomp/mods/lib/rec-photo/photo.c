#include "fm_rec_photo.h"
#include <string.h>

int FM_RecPhoto_parse(struct FM_RecPhoto *out, const char *path, unsigned int epoch)
{
    unsigned int i;
    if (!path) return 0;
    if (path[0] && path[1] == ':' && path[2] == '\\') path += 3;
    if (strlen(path) != 26 || memcmp(path, "DCIM\\", 5) || path[13] != '\\' ||
        memcmp(path + 22, ".JPG", 4)) return 0;
    for (i = 5; i < 22; ++i) {
        char c = path[i];
        if (i == 13 || (c >= '0' && c <= '9')) continue;
        if (i < 8 || i >= 18 || !((c >= 'A' && c <= 'Z') || c == '_')) return 0;
    }
    memcpy(out->folder, path, 13);
    out->folder[13] = 0;
    memcpy(out->name, path + 14, 13);
    out->epoch = epoch;
    return 1;
}

static unsigned int number(const unsigned char *p, unsigned int bytes, int little)
{
    unsigned int i, value = 0;
    for (i = 0; i < bytes; ++i)
        value = (value << 8) | p[little ? bytes - i - 1 : i];
    return value;
}

/* Follow IFD0's ExifIFDPointer to DateTimeOriginal, without trusting lengths
 * or offsets in a partial file. No fallback to a modification date. */
static const unsigned char *original(const unsigned char *tiff, unsigned int n)
{
    int little;
    unsigned int offset, entries, i, step;
    if (n < 8) return 0;
    little = !memcmp(tiff, "II", 2);
    if ((!little && memcmp(tiff, "MM", 2)) || number(tiff + 2, 2, little) != 42) return 0;
    offset = number(tiff + 4, 4, little);
    for (step = 0; step < 2; ++step) {
        if (offset > n - 2) return 0;
        entries = number(tiff + offset, 2, little);
        offset += 2;
        for (i = 0; i < entries; i++, offset += 12) {
            const unsigned char *tag;
            if (n - offset < 12) return 0;
            tag = tiff + offset;
            if (number(tag, 2, little) != (step ? 0x9003u : 0x8769u)) continue;
            if (number(tag + 2, 2, little) != (step ? 2u : 4u) ||
                number(tag + 4, 4, little) != (step ? 20u : 1u)) return 0;
            offset = number(tag + 8, 4, little);
            break;
        }
        if (i == entries) return 0;
    }
    return n >= 20 && offset <= n - 20 ? tiff + offset : 0;
}

int FM_RecPhoto_metadata(unsigned char out[31], const struct FM_RecPhoto *photo, unsigned int size,
                         const unsigned char *jpeg, unsigned int available)
{
    const unsigned char *date = 0;
    unsigned int pos = 2, i;
    static const unsigned char digits[] = {0,1,2,3,5,6,8,9,10,11,12,14,15,17,18};
    if (available < 4 || available > size || size > 64u * 1024 * 1024 ||
        jpeg[0] != 0xff || jpeg[1] != 0xd8) return 0;
    while (pos <= available - 4 && jpeg[pos] == 0xff && jpeg[pos + 1] != 0xda) {
        unsigned int length = number(jpeg + pos + 2, 2, 0);
        if (length < 2) return 0;
        if (jpeg[pos + 1] == 0xe1 && length >= 8 && available - pos >= 10 &&
            !memcmp(jpeg + pos + 4, "Exif\0\0", 6)) {
            unsigned int bytes = available - pos - 10;
            date = original(jpeg + pos + 10, bytes < length - 8 ? bytes : length - 8);
            break;
        }
        pos += length + 2;
    }
    if (!date || date[19] || date[10] != ' ') return 0;
    memcpy(out, photo->name, 12);
    for (i = 0; i < sizeof digits; ++i) {
        unsigned char c = date[digits[i]];
        if (i != 8 && (c < '0' || c > '9')) return 0;
        out[12 + i] = i == 8 ? 'T' : c;
    }
    for (i = 0; i < 4; ++i) out[27 + i] = (unsigned char)(size >> (24 - i * 8));
    return 1;
}
