#include "fm_exif_orientation.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned char image[0x2000] __attribute__((aligned(4096)));

static void put16le(unsigned char *p, unsigned value)
{
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static void put32le(unsigned char *p, unsigned value)
{
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static void put16be(unsigned char *p, unsigned value)
{
    p[0] = (unsigned char)(value >> 8);
    p[1] = (unsigned char)value;
}

static void put32be(unsigned char *p, unsigned value)
{
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

/* Minimal APP1 Exif with one Orientation entry in IFD0 and IFD1. */
static void build_header(int big, unsigned orient0, unsigned orient1)
{
    memset(image, 0, sizeof image);
    image[0] = 0xff; image[1] = 0xd8;
    image[2] = 0xff; image[3] = 0xe1;
    image[4] = 0; image[5] = 52; /* APP1 length: TIFF 44 + 8 */
    memcpy(image + 6, "Exif\0\0", 6);
    unsigned char *tiff = image + 12;
    if (big) {
        tiff[0] = 'M'; tiff[1] = 'M'; put16be(tiff + 2, 42); put32be(tiff + 4, 8);
        put16be(tiff + 8, 1);
        put16be(tiff + 10, 0x0112); put16be(tiff + 12, 3); put32be(tiff + 14, 1);
        put16be(tiff + 18, (unsigned)orient0); put16be(tiff + 20, 0);
        put32be(tiff + 22, 26);
        put16be(tiff + 26, 1);
        put16be(tiff + 28, 0x0112); put16be(tiff + 30, 3); put32be(tiff + 32, 1);
        put16be(tiff + 36, (unsigned)orient1); put16be(tiff + 38, 0);
        put32be(tiff + 40, 0);
    } else {
        tiff[0] = 'I'; tiff[1] = 'I'; put16le(tiff + 2, 42); put32le(tiff + 4, 8);
        put16le(tiff + 8, 1);
        put16le(tiff + 10, 0x0112); put16le(tiff + 12, 3); put32le(tiff + 14, 1);
        put16le(tiff + 18, (unsigned)orient0); put16le(tiff + 20, 0);
        put32le(tiff + 22, 26);
        put16le(tiff + 26, 1);
        put16le(tiff + 28, 0x0112); put16le(tiff + 30, 3); put32le(tiff + 32, 1);
        put16le(tiff + 36, (unsigned)orient1); put16le(tiff + 38, 0);
        put32le(tiff + 40, 0);
    }
}

int main(void)
{
    const unsigned available = 0x1000;
    unsigned ifd1 = 99;
    for (int big = 0; big <= 1; ++big) {
        build_header(big, 8, 8);
        assert(FM_PictureMetadata_readOrientation(image, available, &ifd1) == 8);
        assert(ifd1 == 8);
        /* Matching stock values are rewritten in both IFD0 and IFD1. */
        assert(FM_PictureMetadata_editOrientation(image, available, 8, 6) == 2);
        assert(FM_PictureMetadata_readOrientation(image, available, &ifd1) == 6);
        assert(ifd1 == 6);
        /* A second call with the old stock value changes nothing. */
        assert(FM_PictureMetadata_editOrientation(image, available, 8, 3) == 0);
        assert(FM_PictureMetadata_readOrientation(image, available, &ifd1) == 6);
        assert(ifd1 == 6);
        /* Only a tag still holding the stock value is rewritten. */
        build_header(big, 8, 1);
        assert(FM_PictureMetadata_editOrientation(image, available, 8, 1) == 1);
        assert(FM_PictureMetadata_readOrientation(image, available, &ifd1) == 1);
        assert(ifd1 == 1);
        /* Invalid arguments and a missing tag leave the header alone. */
        build_header(big, 8, 8);
        assert(FM_PictureMetadata_editOrientation(image, available, 0, 1) == 0);
        assert(FM_PictureMetadata_editOrientation(image, available, 8, 9) == 0);
        assert(FM_PictureMetadata_readOrientation(image, available, 0) == 8);
    }
    puts("exif orientation ok");
    return 0;
}
