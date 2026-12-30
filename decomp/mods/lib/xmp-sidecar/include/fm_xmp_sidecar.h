/* XMP sidecar for a RAW frame: aspect crop and playback marks, plain C. */
#ifndef FM_XMP_SIDECAR_H
#define FM_XMP_SIDECAR_H

#include <stdint.h>
#include "fm_capture_crop.h"

/* Largest sidecar this library reads or writes, including the frame. */
#define FM_XMP_SIDECAR_MAX 2048u

/* Result of FM_XmpSidecar_decode. */
#define FM_XMP_SIDECAR_ABSENT 0
#define FM_XMP_SIDECAR_OURS 1
#define FM_XMP_SIDECAR_FOREIGN 2

/* One sidecar's contents. crop holds the four edge texts exactly as written
 * ("0.223039", order Top, Left, Bottom, Right). pick is -1 reject, 0 none or
 * 1 pick; rating is 0..5; captured is seconds since 1970 (0 unknown). */
struct FM_XmpSidecar {
    uint8_t has_crop;
    char crop[4][9];
    int8_t pick;
    uint8_t rating;
    uint32_t captured;
};

/* Writes the sidecar text (no NUL) and returns its length, 0 when the sidecar
 * has nothing to say (no crop, no pick, rating 0), or -1 when it does not fit
 * in capacity or a field is invalid. */
int FM_XmpSidecar_encode(const struct FM_XmpSidecar *sidecar, char *out, unsigned int capacity);

/* Returns FM_XMP_SIDECAR_OURS and fills out for a file this composer could
 * have written (including every crop-only packet), FM_XMP_SIDECAR_ABSENT for
 * length 0, or FM_XMP_SIDECAR_FOREIGN for anything else. out is cleared on
 * every return. */
int FM_XmpSidecar_decode(const char *text, unsigned int length, struct FM_XmpSidecar *out);

/* Clears every field: no crop, pick 0, rating 0, captured 0. */
void FM_XmpSidecar_clear(struct FM_XmpSidecar *sidecar);

/* Fills crop (has_crop 1) from a rectangle, as raw_crop_xmp formats it:
 * the same eight-character texts for top, left, bottom and right. Returns 0,
 * or -1 for an edge outside the frame (leaving has_crop 0). */
int FM_XmpSidecar_setCrop(struct FM_XmpSidecar *sidecar, const struct FM_crop_rectangle *crop);

#endif
