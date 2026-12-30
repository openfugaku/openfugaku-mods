/* EXR II: a canvas around the photograph, up to the encoder class the stock 9600x2160 panorama
 * JPEG proves: its pixel area and packed Y0 Y1 Cb Cr bytes. */
#ifndef FM_PICTURE_CANVAS_FACTS_H
#define FM_PICTURE_CANVAS_FACTS_H

#define FM_PICTURE_CANVAS_GROWS 1
#define FM_PICTURE_CANVAS_INSETS 0
#define FM_PICTURE_CANVAS_FITS 0
#define FM_PICTURE_CANVAS_SCALES 0
/* Width and height alignment, the largest width, height, pixel count and byte count. */
#define FM_PICTURE_CANVAS_LIMITS {16, 8, 16384, 16384, 9600u * 2160u, 9600u * 2160u * 2u}

#endif
