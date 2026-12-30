#ifndef FM_EXIF_DIMENSIONS_H
#define FM_EXIF_DIMENSIONS_H

unsigned int FM_PictureMetadata_editDimensions(unsigned char *file, unsigned int available,
    unsigned int stock_width, unsigned int stock_height,
    unsigned int width, unsigned int height);

/* Move the MakerNote's FocusPixel by (dx, dy) into a picture of width x
 * height; a point outside it is marked absent. Returns 1 when it was there. */
int FM_PictureMetadata_editFocusPixel(unsigned char *file, unsigned int available, int dx, int dy,
    unsigned int width, unsigned int height);

#endif
