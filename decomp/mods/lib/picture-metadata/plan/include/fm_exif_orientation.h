#ifndef FM_EXIF_ORIENTATION_H
#define FM_EXIF_ORIENTATION_H

/* The Exif Orientation tag (0x0112) of IFD0 in the APP1 header at `file`, of
 * which `available` bytes are readable: 1..8, or 0 when absent or malformed.
 * When non-NULL, *ifd1_orientation receives the thumbnail IFD1's (0 when
 * absent). */
unsigned int FM_PictureMetadata_readOrientation(unsigned char *file, unsigned int available,
    unsigned int *ifd1_orientation);

/* Rewrite the Orientation tags of IFD0 and IFD1 that still hold
 * `stock_orientation`. Returns the number of tags rewritten (0..2). */
unsigned int FM_PictureMetadata_editOrientation(unsigned char *file, unsigned int available,
    unsigned int stock_orientation, unsigned int orientation);

#endif
