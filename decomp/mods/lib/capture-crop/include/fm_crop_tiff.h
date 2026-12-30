#ifndef FM_CROP_TIFF_H
#define FM_CROP_TIFF_H

static inline unsigned int FM_CropTiff_read16(const unsigned char *value)
{ return value[0] | ((unsigned int)value[1] << 8); }
static inline unsigned int FM_CropTiff_read32(const unsigned char *value)
{ return value[0] | ((unsigned int)value[1] << 8) | ((unsigned int)value[2] << 16) |
         ((unsigned int)value[3] << 24); }
static inline void FM_CropTiff_write32(unsigned char *value, unsigned int number)
{ value[0] = number; value[1] = number >> 8; value[2] = number >> 16; value[3] = number >> 24; }

static inline unsigned char *FM_CropTiff_entry(unsigned char *tiff, unsigned int tiff_size,
                                unsigned int ifd, unsigned int tag)
{
    unsigned int count, index;
    if (ifd > tiff_size || tiff_size - ifd < 2) return 0;
    count = FM_CropTiff_read16(tiff + ifd);
    if (count > (tiff_size - ifd - 2) / 12) return 0;
    for (index = 0; index < count; ++index) {
        unsigned char *row = tiff + ifd + 2 + index * 12;
        if (FM_CropTiff_read16(row) == tag) return row;
    }
    return 0;
}

/* A stock header is bounded by its returned extent before APP1 is finalized. */
static inline unsigned char *FM_CropTiff_header(unsigned char *header, unsigned int size)
{
    if (!header || size < 20 || header[0] != 0xff || header[1] != 0xd8 ||
        header[2] != 0xff || header[3] != 0xe1 || header[6] != 'E' || header[7] != 'x' ||
        header[8] != 'i' || header[9] != 'f' || header[10] || header[11] ||
        header[12] != 'I' || header[13] != 'I' || header[14] != 42 || header[15]) return 0;
    return header + 12;
}

#endif
