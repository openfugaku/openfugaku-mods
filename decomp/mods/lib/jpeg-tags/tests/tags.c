/* A small photo header with one tag in each directory. Every shorter and every damaged copy is read without leaving it. */
#include "fm_jpeg_tags.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static unsigned char photo[256];
static unsigned int tiff; /* its place in the photo */

static void put(unsigned int at, unsigned int value, unsigned int bytes)
{
    while (bytes--) {
        photo[tiff + at++] = (unsigned char)value;
        value >>= 8;
    }
}

static void entry(unsigned int at, unsigned int tag, unsigned int type, unsigned int count, unsigned int value)
{
    put(at, tag, 2);
    put(at + 2u, type, 2);
    put(at + 4u, count, 4);
    put(at + 8u, value, 4);
}

static unsigned int make(void)
{
    static const unsigned char start[] = {0xff, 0xd8, 0xff, 0xe0, 0, 4, 1, 2, 0xff, 0xe1, 0, 0, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', '*', 0, 8, 0, 0, 0};
    memcpy(photo, start, sizeof start);
    tiff = 18;
    put(8, 2, 2); /* the main directory */
    entry(10, 0x132, 2, 20, 130);
    entry(22, 0x8769, 4, 1, 40);
    put(40, 2, 2); /* EXIF */
    entry(42, 0x9003, 2, 20, 150);
    entry(54, 0x927c, 7, 40, 72);
    memcpy(photo + tiff + 72, "FUJIFILM", 8); /* MakerNote, with its own places */
    put(80, 12, 4);
    put(84, 1, 2);
    entry(86, 0x1f06, 4, 1, 0x80000015u);
    memcpy(photo + tiff + 130, "2026:12:03 10:11:12", 20);
    memcpy(photo + tiff + 150, "2026:12:02 17:18:51", 20);
    photo[11] = 2 + 6 + 170;
    return tiff + 170u;
}

#define ANY ~0u

static const unsigned char *find(const unsigned char *file, unsigned int bytes, enum FM_JpegTagsDirectory directory, unsigned int tag,
                                 unsigned int want)
{
    unsigned int size = 0, i;
    const unsigned char *value = FM_JpegTags_find(file, bytes, directory, tag, &size);
    volatile unsigned char read;
    assert(want == ANY || size == want);
    for (i = 0; value && i < size; ++i)
        read = value[i];
    (void)read;
    return value;
}

int main(void)
{
    static const struct { enum FM_JpegTagsDirectory directory; unsigned int tag; } tags[] = {
        {FM_JPEG_TAGS_IMAGE, 0x132}, {FM_JPEG_TAGS_EXIF, 0x9003}, {FM_JPEG_TAGS_MAKERNOTE, 0x1f06}};
    unsigned int bytes = make(), length, at, value, tag;
    assert(!memcmp(find(photo, bytes, FM_JPEG_TAGS_IMAGE, 0x132, 20), "2026:12:03", 10));
    assert(!memcmp(find(photo, bytes, FM_JPEG_TAGS_EXIF, 0x9003, 20), "2026:12:02", 10));
    assert(!memcmp(find(photo, bytes, FM_JPEG_TAGS_MAKERNOTE, 0x1f06, 4), "\x15\0\0\x80", 4));
    assert(!find(photo, bytes, FM_JPEG_TAGS_MAKERNOTE, 0x1401, 0));
    assert(!find(photo, bytes, FM_JPEG_TAGS_IMAGE, 0x9003, 0));
    for (length = 0; length < bytes; ++length) { /* sanitizers watch the copy's end */
        unsigned char *cut = malloc(length ? length : 1u);
        memcpy(cut, photo, length);
        for (tag = 0; tag < 3; ++tag)
            assert(!find(cut, length, tags[tag].directory, tags[tag].tag, ANY));
        free(cut);
    }
    for (at = 0; at < bytes; ++at)
        for (value = 0; value < 256; value += 15) {
            unsigned char *bad = malloc(bytes);
            memcpy(bad, photo, bytes);
            bad[at] = (unsigned char)value;
            for (tag = 0; tag < 3; ++tag)
                (void)find(bad, bytes, tags[tag].directory, tags[tag].tag, ANY);
            free(bad);
        }
    return 0;
}
