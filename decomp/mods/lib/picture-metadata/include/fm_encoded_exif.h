#ifndef FM_ENCODED_EXIF_H
#define FM_ENCODED_EXIF_H

/* Rewrite both Exif pixel-dimension tags in the APP1 header immediately before
 * `destination` when they still match the supplied dimensions. Returns the
 * number of tags rewritten; malformed or unrelated headers are left alone. */
unsigned int FM_PictureMetadata_rewriteDimensions(unsigned int destination,
    unsigned int stock_width, unsigned int stock_height,
    unsigned int width, unsigned int height);

/* Move the MakerNote's FocusPixel (0x1023) of the same header by (dx, dy) into
 * a picture of width x height; a point outside it is marked absent. */
int FM_PictureMetadata_moveFocusPixel(unsigned int destination, int dx, int dy,
    unsigned int width, unsigned int height);

/* Rewrite the Exif Orientation tags of the picture and its thumbnail in the
 * same header when they still hold `stock_orientation`. Returns the number of
 * tags rewritten (0..2). */
unsigned int FM_PictureMetadata_rewriteOrientation(unsigned int destination,
    unsigned int stock_orientation, unsigned int orientation);

#endif
