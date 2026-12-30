#include "x70_tar.h"

#include <assert.h>
#include <string.h>

static unsigned char image[4096];
static unsigned int used;

static int stage(mtar_t *tar, const void *data, unsigned size)
{
    (void)tar;
    assert(used + size <= sizeof image);
    memcpy(image + used, data, size);
    used += size;
    return MTAR_ESUCCESS;
}

/* An octal number as the header writes it, up to the NUL or a space. */
static unsigned int octal(const char *field)
{
    unsigned int value = 0;
    while (*field >= '0' && *field <= '7')
        value = value * 8 + (unsigned int)(*field++ - '0');
    return value;
}

int main(void)
{
    mtar_t tar;
    memset(&tar, 0, sizeof tar);
    tar.write = stage;

    assert(mtar_write_file_header(&tar, "hello.txt", 5) == MTAR_ESUCCESS);
    assert(used == 512);
    assert(memcmp(image, "hello.txt", 10) == 0);
    assert(memcmp(image + 100, "664", 4) == 0);   /* mode, owner 0, group 0 */
    assert(memcmp(image + 108, "0", 2) == 0);
    assert(memcmp(image + 124, "5", 2) == 0);     /* size */
    assert(image[156] == '0');                    /* regular file */
    /* The checksum counts every other byte with the field itself as spaces. */
    unsigned int sum = 256;
    for (unsigned int i = 0; i < 148; ++i)
        sum += image[i];
    for (unsigned int i = 156; i < 512; ++i)
        sum += image[i];
    assert(octal((const char *)image + 148) == sum);

    assert(mtar_write_data(&tar, "world", 5) == MTAR_ESUCCESS);
    assert(used == 1024);                         /* data and its zero padding */
    assert(memcmp(image + 512, "world", 5) == 0);
    for (unsigned int i = 517; i < 1024; ++i)
        assert(image[i] == 0);

    assert(mtar_finalize(&tar) == MTAR_ESUCCESS);
    assert(used == 2048);                         /* two empty records */
    for (unsigned int i = 1024; i < used; ++i)
        assert(image[i] == 0);
    return 0;
}
