#include "fm_crop_jpeg.h"
#include "fm_crop_tiff.h"

/* Optional FocalLengthIn35mmFilm. Preserve optical FocalLength,
 * unknown (zero) values and the two padding bytes of the SHORT. */
static void scale_focal_35mm(unsigned char *tiff, unsigned int extent, unsigned int exif, unsigned int zoom)
{
    unsigned char *f = FM_CropTiff_entry(tiff, extent, exif, 0xa405);
    if (f && FM_CropTiff_read16(f + 2) == 3 && FM_CropTiff_read32(f + 4) == 1) {
        unsigned int mm = (FM_CropTiff_read16(f + 8) * zoom + 50) / 100;
        if (mm && mm <= 65535) {
            f[8] = mm;
            f[9] = mm >> 8;
        }
    }
}

/* The Exif IFD's offset in tiff, or zero. */
static unsigned int exif_ifd(unsigned char *tiff, unsigned int extent)
{
    unsigned char *pointer = FM_CropTiff_entry(tiff, extent, FM_CropTiff_read32(tiff + 4), 0x8769);
    if (!pointer || FM_CropTiff_read16(pointer + 2) != 4 || FM_CropTiff_read32(pointer + 4) != 1) return 0;
    return FM_CropTiff_read32(pointer + 8);
}

int FM_capture_crop_scale_exif_focal(unsigned char *header, unsigned int size, unsigned int zoom)
{
    unsigned char *tiff = FM_CropTiff_header(header, size);
    unsigned int exif;
    if (!tiff || zoom <= 100 || zoom > 10000) return 0;
    exif = exif_ifd(tiff, size - 12);
    if (!exif) return 0;
    scale_focal_35mm(tiff, size - 12, exif, zoom);
    return 1;
}

int FM_capture_crop_set_exif_output(unsigned char *header, unsigned int size,
                                        unsigned int width, unsigned int height,
                                        unsigned int expected_width, unsigned int expected_height,
                                        unsigned int zoom)
{
    unsigned char *tiff = FM_CropTiff_header(header, size), *x, *y;
    unsigned int exif, extent;
    if (!tiff || !width || !height || width > 65535 || height > 65535) return 0;
    if (zoom < 100 || zoom > 10000 || (zoom > 100 && (width >= expected_width || !expected_height)))
        return 0;
    extent = size - 12;
    exif = exif_ifd(tiff, extent);
    if (!exif) return 0;
    x = FM_CropTiff_entry(tiff, extent, exif, 0xa002);
    y = FM_CropTiff_entry(tiff, extent, exif, 0xa003);
    /* Validate both rows before changing either value. */
    if (!x || !y || FM_CropTiff_read16(x + 2) != 4 || FM_CropTiff_read32(x + 4) != 1 ||
        FM_CropTiff_read16(y + 2) != 4 || FM_CropTiff_read32(y + 4) != 1) return 0;
    if ((expected_width || expected_height) &&
        (FM_CropTiff_read32(x + 8) != expected_width || FM_CropTiff_read32(y + 8) != expected_height))
        return 0;
    if (zoom > 100) scale_focal_35mm(tiff, extent, exif, zoom);
    FM_CropTiff_write32(x + 8, width);
    FM_CropTiff_write32(y + 8, height);
    return 1;
}
