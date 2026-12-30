/* Host check for the RAF record editor: appends keep TIFF tag order, existing
 * records are replaced in place, and a length mismatch is refused. */
#include "fm_raf_metadata.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int metadata_write_raf_tags(void *destination, const void *source);

#define BUFFER 256

const unsigned short metadata_raf_tags[10] =
    {0x100, 0x110, 0x111, 0x112, 0x113, 0x130, 0x131, 0x141, 0x9650, 0xc000};

static void put16(unsigned char *at, unsigned int value)
{ at[0] = value >> 8; at[1] = value; }
static void put32(unsigned char *at, unsigned int value)
{ put16(at, value >> 16); put16(at + 2, value); }

static unsigned int read16(const unsigned char *at)
{ return FM_PictureMetadata_read16(at); }

static unsigned int count(const unsigned char *tags)
{ return ((unsigned int)tags[0] << 24) | ((unsigned int)tags[1] << 16) |
         ((unsigned int)tags[2] << 8) | tags[3]; }

static unsigned int tags_order(const unsigned char *tags, unsigned int *order)
{
    unsigned int total = count(tags), index, cursor = 4;
    for (index = 0; index < total; ++index) {
        order[index] = read16(tags + cursor);
        cursor += 4 + read16(tags + cursor + 2);
    }
    return cursor;
}

static unsigned int stock_tags(unsigned char *tags)
{
    static const struct { unsigned short tag, length; unsigned char value[4]; } records[] = {
        {0x100, 4, {0x0c, 0xe0, 0x13, 0x80}},
        {0x110, 4, {0, 16, 0, 24}},
        {0x111, 4, {0x0c, 0xc0, 0x13, 0x20}},
        {0x112, 4, {0, 7, 0, 8}},
        {0x113, 4, {0, 7, 0, 8}},
        {0x130, 4, {0, 0, 0, 0}},
        {0x131, 36, {0}},
        {0x141, 4, {0, 0, 0, 1}},
        {0x9650, 4, {0, 0, 0, 0}},
        {0xc000, 8, {0, 0, 0, 1}},
    };
    unsigned int index, cursor = 4;
    put32(tags, sizeof records / sizeof records[0]);
    for (index = 0; index < sizeof records / sizeof records[0]; ++index) {
        put16(tags + cursor, records[index].tag);
        put16(tags + cursor + 2, records[index].length);
        memset(tags + cursor + 4, 0, records[index].length);
        memcpy(tags + cursor + 4, records[index].value, 4);
        cursor += 4 + records[index].length;
    }
    return cursor;
}

/* Like the stock writer: a null destination only measures. RAFData is larger
 * than the library's measuring scratch. */
int raf_write_tag_records(const unsigned char *source, unsigned char *destination,
                          const unsigned short *tags, unsigned int tag_count)
{
    unsigned int index, cursor = 4, length;
    (void)source;
    if (destination) put32(destination, tag_count);
    for (index = 0; index < tag_count; ++index) {
        length = tags[index] == 0xc000 ? 2000 : 4;
        if (destination) {
            put16(destination + cursor, tags[index]);
            put16(destination + cursor + 2, length);
            memset(destination + cursor + 4, 0, length);
        }
        cursor += 4 + length;
    }
    return cursor;
}
static int add_aspect(unsigned char *tags, int size)
{
    static const unsigned char value[4] = {0, 16, 0, 9};
    if (!FM_PictureMetadata_rafField(tags, size, 0x111, 4)) return size;
    return FM_PictureMetadata_appendRaf(tags, size, 0x115, value, sizeof value);
}

static void measure_matches_write(void)
{
    static struct FM_RafTransform transform = {add_aspect, 0};
    static unsigned char written[4096];
    int stock = metadata_write_raf_tags(0, 0);
    FM_PictureMetadata_registerRaf(&transform);
    assert(metadata_write_raf_tags(written, 0) == stock + 8);
    assert(metadata_write_raf_tags(0, 0) == stock + 8);
}

int main(void)
{
    unsigned char tags[BUFFER];
    unsigned int size = stock_tags(tags), order[32], index;
    const unsigned char aspect[4] = {0, 16, 0, 9};
    const unsigned char one[4] = {0, 0, 0, 1};
    const unsigned char corner[4] = {1, 0, 0, 128}, window[4] = {2, 0, 2, 0};
    const unsigned char trailing[4] = {0, 0, 0, 7};

    assert(FM_PictureMetadata_rafField(tags, size, 0x115, 4) == 0);
    size = FM_PictureMetadata_appendRaf(tags, size, 0x115, aspect, sizeof aspect);
    size = FM_PictureMetadata_appendRaf(tags, size, 0x117, one, sizeof one);
    size = FM_PictureMetadata_appendRaf(tags, size, 0x118, corner, sizeof corner);
    size = FM_PictureMetadata_appendRaf(tags, size, 0x119, window, sizeof window);
    assert(count(tags) == 14);
    assert(tags_order(tags, order) == size);
    for (index = 1; index < 14; ++index) assert(order[index] > order[index - 1]);
    /* The zoom records sit between 0x113 and 0xc000, as real RAFs do. */
    for (index = 0; index < 14; ++index) {
        if (order[index] == 0x113) break;
    }
    assert(order[index + 1] == 0x115 && order[index + 2] == 0x117);
    assert(order[index + 3] == 0x118 && order[index + 4] == 0x119);
    assert(order[index + 5] == 0x130);
    assert(order[13] == 0xc000);
    assert(memcmp(FM_PictureMetadata_rafField(tags, size, 0x115, 4), aspect, 4) == 0);
    assert(memcmp(FM_PictureMetadata_rafField(tags, size, 0x118, 4), corner, 4) == 0);
    assert(FM_PictureMetadata_rafField(tags, size, 0x117, 3) == 0);

    /* A later capture replaces the values without adding records. */
    size = FM_PictureMetadata_appendRaf(tags, size, 0x119, trailing, sizeof trailing);
    assert(count(tags) == 14);
    assert(memcmp(FM_PictureMetadata_rafField(tags, size, 0x119, 4), trailing, 4) == 0);
    assert(tags_order(tags, order) == size);

    /* A different length for an existing tag is refused, not written. */
    {
        const unsigned char longer[6] = {1, 2, 3, 4, 5, 6};
        unsigned int before = size;
        size = FM_PictureMetadata_appendRaf(tags, before, 0x119, longer, sizeof longer);
        assert(size == before && count(tags) == 14);
    }

    /* A tag above every record still appends at the end. */
    size = FM_PictureMetadata_appendRaf(tags, size, 0xd000, corner, sizeof corner);
    assert(count(tags) == 15);
    assert(tags_order(tags, order) == size);
    assert(order[14] == 0xd000);

    measure_matches_write();

    puts("raf record order ok");
    return 0;
}

