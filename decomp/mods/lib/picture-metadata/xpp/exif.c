#include "../include/fm_encoded_exif.h"
#include "fm_exif_dimensions.h"
#include "fm_exif_orientation.h"

/* The camera builds the file's header in front of the picture it encodes. */
static unsigned char *header_before(unsigned int destination, unsigned int *available)
{
    unsigned int address = destination & ~0xfffu;
    for (;;) {
        unsigned char *page = (unsigned char *)address;
        if (page[0] == 0xff && page[1] == 0xd8 && page[2] == 0xff &&
            page[3] == 0xe1 && page[6] == 'E' && page[7] == 'x' &&
            page[8] == 'i' && page[9] == 'f' && !page[10] && !page[11]) {
            *available = destination - address;
            return page;
        }
        if (address < 0x1000 || destination - address + 0x1000 > 0x40000) return 0;
        address -= 0x1000;
    }
}

unsigned int FM_PictureMetadata_rewriteDimensions(unsigned int destination,
    unsigned int stock_width, unsigned int stock_height,
    unsigned int width, unsigned int height)
{
    unsigned int available;
    unsigned char *file = header_before(destination, &available);
    return file ? FM_PictureMetadata_editDimensions(file, available, stock_width, stock_height, width, height) : 0;
}

int FM_PictureMetadata_moveFocusPixel(unsigned int destination, int dx, int dy,
    unsigned int width, unsigned int height)
{
    unsigned int available;
    unsigned char *file = header_before(destination, &available);
    return file ? FM_PictureMetadata_editFocusPixel(file, available, dx, dy, width, height) : 0;
}

unsigned int FM_PictureMetadata_rewriteOrientation(unsigned int destination,
    unsigned int stock_orientation, unsigned int orientation)
{
    unsigned int available;
    unsigned char *file = header_before(destination, &available);
    return file ? FM_PictureMetadata_editOrientation(file, available, stock_orientation, orientation) : 0;
}
