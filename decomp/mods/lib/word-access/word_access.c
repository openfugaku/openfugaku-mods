#include "fm_word_access.h"

unsigned int FM_readLe16(const void *bytes)
{
    const unsigned char *p = bytes;
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

unsigned int FM_readLe32(const void *bytes)
{
    const unsigned char *p = bytes;
    return (unsigned int)p[0] | (unsigned int)p[1] << 8 |
           (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24;
}

void FM_writeLe16(void *bytes, unsigned int value)
{
    unsigned char *p = bytes;
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

void FM_writeLe32(void *bytes, unsigned int value)
{
    unsigned char *p = bytes;
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}
