#ifndef RAW_CROP_XMP_H
#define RAW_CROP_XMP_H

/* Bytes of every sidecar (the round-4 packet with eight-character edges). */
#define RAW_CROP_XMP_BYTES 544

#include "fm_capture_crop.h"

/* Writes the packet (RAW_CROP_XMP_BYTES, no NUL) and returns its length, or
 * -1 for an edge outside the frame. */
int raw_crop_xmp(char *out, const struct FM_crop_rectangle *crop);

#endif
