#include "fm_gpt_partition.h"

static unsigned int word(const unsigned char *p)
{
    return p[0] | (unsigned int)p[1] << 8 | (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24;
}

unsigned int FM_GptPartitionStart(unsigned char *sector, unsigned int fallback, FM_GptRead read, void *context)
{
    static const unsigned char signature[8] = {'E', 'F', 'I', ' ', 'P', 'A', 'R', 'T'};
    if (sector[0x1c2] != 0xee || read(context, 1, sector))
        return fallback;
    for (int i = 0; i < 8; i++)
        if (sector[i] != signature[i])
            return fallback;
    unsigned int entries = word(sector + 72), size = word(sector + 84);
    if (size - 1 >= 512 || read(context, entries, sector))
        return fallback;
    for (unsigned int at = 0; at + size <= 512; at += size) {
        /* Basic Data GUID EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, first four bytes */
        if (word(sector + at) == 0xebd0a0a2u && word(sector + at + 36) == 0 && word(sector + at + 32))
            return word(sector + at + 32);
    }
    return fallback;
}
