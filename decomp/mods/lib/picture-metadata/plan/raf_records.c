#include "include/fm_raf_records.h"

unsigned int FM_PictureMetadata_read16(const unsigned char *value)
{ return ((unsigned int)value[0] << 8) | value[1]; }
void FM_PictureMetadata_write16(unsigned char *value, unsigned int number)
{ value[0] = number >> 8; value[1] = number; }
static unsigned int read32(const unsigned char *value)
{ return (FM_PictureMetadata_read16(value) << 16) | FM_PictureMetadata_read16(value + 2); }
static void write32(unsigned char *value, unsigned int number)
{ FM_PictureMetadata_write16(value, number >> 16); FM_PictureMetadata_write16(value + 2, number); }

unsigned char *FM_PictureMetadata_rafField(unsigned char *tags, int size, unsigned int tag,
                                   unsigned int length)
{
    unsigned int count, index, cursor = 4, field_length;
    unsigned char *found = 0;
    if (size < 4) return 0;
    count = read32(tags);
    for (index = 0; index < count; ++index) {
        if (cursor + 4 > (unsigned int)size) return 0;
        field_length = FM_PictureMetadata_read16(tags + cursor + 2);
        if (cursor + 4 + field_length > (unsigned int)size) return 0;
        if (FM_PictureMetadata_read16(tags + cursor) == tag && field_length == length)
            found = tags + cursor + 4;
        cursor += 4 + field_length;
    }
    return cursor == (unsigned int)size ? found : 0;
}
int FM_PictureMetadata_appendRaf(unsigned char *tags, int size, unsigned int tag,
                         const unsigned char *value, unsigned int length)
{
    unsigned int count, index, cursor = 4, field_length, at = size, total = 4 + length;
    if (size < 4) return size;
    count = read32(tags);
    /* TIFF readers expect ascending tags; stock tables are sorted too. */
    for (index = 0; index < count; ++index) {
        if (cursor + 4 > (unsigned int)size) return size;
        field_length = FM_PictureMetadata_read16(tags + cursor + 2);
        if (cursor + 4 + field_length > (unsigned int)size) return size;
        if (FM_PictureMetadata_read16(tags + cursor) == tag) {
            if (field_length != length) return size;
            for (index = 0; index < length; ++index) tags[cursor + 4 + index] = value[index];
            return size;
        }
        if (FM_PictureMetadata_read16(tags + cursor) > tag) { at = cursor; break; }
        cursor += 4 + field_length;
    }
    for (index = size; index > at; --index) tags[index + total - 1] = tags[index - 1];
    FM_PictureMetadata_write16(tags + at, tag);
    FM_PictureMetadata_write16(tags + at + 2, length);
    for (index = 0; index < length; ++index) tags[at + 4 + index] = value[index];
    write32(tags, count + 1);
    return size + total;
}
