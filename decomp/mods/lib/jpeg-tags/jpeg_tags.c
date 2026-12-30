#include "fm_jpeg_tags.h"

#define EXIF_HEADER 6u       /* "Exif", 0, 0 */
#define MAKERNOTE_HEADER 12u /* "FUJIFILM" and the place of the directory, from the start of the MakerNote */
#define EXIF_DIRECTORY 0x8769u
#define MAKERNOTE 0x927cu

struct block {
    const unsigned char *start;
    unsigned int bytes;
};

static unsigned int short_at(const unsigned char *at)
{
    return at[0] | (unsigned int)at[1] << 8;
}

static unsigned int long_at(const unsigned char *at)
{
    return short_at(at) | short_at(at + 2) << 16;
}

static int same(const unsigned char *at, const char *text, unsigned int bytes)
{
    while (bytes--)
        if (at[bytes] != (unsigned char)text[bytes])
            return 0;
    return 1;
}

static struct block tiff_of(const unsigned char *jpeg, unsigned int bytes)
{
    const struct block none = {0, 0};
    unsigned int at = 2, length;
    if (bytes < 2u || jpeg[0] != 0xff || jpeg[1] != 0xd8)
        return none;
    for (; bytes - at >= 4u && jpeg[at] == 0xff && jpeg[at + 1u] != 0xda; at += 2u + length) {
        length = (unsigned int)jpeg[at + 2u] << 8 | jpeg[at + 3u];
        if (length < 2u || length > bytes - at - 2u)
            return none;
        if (jpeg[at + 1u] == 0xe1 && length >= 2u + EXIF_HEADER + 8u && same(jpeg + at + 4u, "Exif\0", EXIF_HEADER)) {
            const struct block tiff = {jpeg + at + 4u + EXIF_HEADER, length - 2u - EXIF_HEADER};
            return same(tiff.start, "II*", 4) ? tiff : none;
        }
    }
    return none;
}

/* The value of a tag in the directory at `at`; places in it count from the start of the block. */
static struct block value_of(struct block in, unsigned int at, unsigned int tag)
{
    static const unsigned char sizes[] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8};
    const struct block none = {0, 0};
    unsigned int entries;
    if (in.bytes < 2u || at > in.bytes - 2u)
        return none;
    entries = short_at(in.start + at);
    for (at += 2u; entries-- && in.bytes - at >= 12u; at += 12u) {
        const unsigned char *entry = in.start + at;
        unsigned int type = short_at(entry + 2), count = long_at(entry + 4), place = at + 8u;
        if (short_at(entry) != tag)
            continue;
        if (type >= sizeof sizes || !sizes[type] || !count || count > in.bytes / sizes[type])
            return none;
        count *= sizes[type];
        if (count > 4u)
            place = long_at(entry + 8);
        return place <= in.bytes - count ? (struct block){in.start + place, count} : none;
    }
    return none;
}

const unsigned char *FM_JpegTags_find(const unsigned char *jpeg, unsigned int bytes, enum FM_JpegTagsDirectory directory,
                                      unsigned int tag, unsigned int *value_bytes)
{
    struct block in = tiff_of(jpeg, bytes), value = {0, 0};
    unsigned int at = in.start ? long_at(in.start + 4) : 0;
    if (in.start && directory != FM_JPEG_TAGS_IMAGE) {
        value = value_of(in, at, EXIF_DIRECTORY);
        if (value.bytes != 4u)
            return 0;
        at = long_at(value.start);
    }
    if (in.start && directory == FM_JPEG_TAGS_MAKERNOTE) {
        in = value_of(in, at, MAKERNOTE);
        if (in.bytes < MAKERNOTE_HEADER || !same(in.start, "FUJIFILM", 8))
            return 0;
        at = long_at(in.start + 8);
    }
    value = value_of(in, at, tag);
    *value_bytes = value.bytes;
    return value.start;
}
