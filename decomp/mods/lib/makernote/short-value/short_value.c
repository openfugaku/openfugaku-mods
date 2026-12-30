#include "x70_makernote_short.h"

#define MAKER_ENTRIES_MAX 512u

static const unsigned char *maker_value(const unsigned char *directory, int result,
                                        unsigned int tag, unsigned int type)
{
    unsigned int count, index;
    if (!directory || result < 2)
        return 0;
    count = (unsigned int)directory[0] | ((unsigned int)directory[1] << 8);
    if (count > ((unsigned int)result - 2u) / 12u || count > MAKER_ENTRIES_MAX)
        return 0;
    for (index = 0; index < count; ++index) {
        const unsigned char *entry = directory + 2u + index * 12u;
        if (((unsigned int)entry[0] | ((unsigned int)entry[1] << 8)) == tag &&
            ((unsigned int)entry[2] | ((unsigned int)entry[3] << 8)) == type &&
            entry[4] == 1u && !entry[5] && !entry[6] && !entry[7])
            return entry + 8u;
    }
    return 0;
}

int x70_makernote_short_value(const unsigned char *directory, int result, unsigned int tag)
{
    const unsigned char *value = maker_value(directory, result, tag, X70_MAKERNOTE_SHORT);
    return value ? (int)((unsigned int)value[0] | ((unsigned int)value[1] << 8)) : -1;
}

int x70_makernote_long_value(const unsigned char *directory, int result, unsigned int tag,
                             unsigned int *out)
{
    const unsigned char *value;
    if (!out)
        return 0;
    value = maker_value(directory, result, tag, X70_MAKERNOTE_LONG);
    if (!value)
        return 0;
    *out = (unsigned int)value[0] | ((unsigned int)value[1] << 8) |
           ((unsigned int)value[2] << 16) | ((unsigned int)value[3] << 24);
    return 1;
}
