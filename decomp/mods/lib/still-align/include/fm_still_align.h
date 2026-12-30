#ifndef FM_STILL_ALIGN_H
#define FM_STILL_ALIGN_H
#include <stdint.h>
#include "image_registration.h"

/* Aligning one developed still to another of the same size. Pictures are packed
 * Y0 Y1 Cb Cr, two bytes a pixel, up to FM_STILL_ALIGN_MAX_WIDTH pixels wide.
 * Every call works on ordinary memory only: the caller keeps caches and
 * devices coherent, and may sleep between calls. */
enum {
    FM_STILL_ALIGN_REDUCTION = 4,       /* pixels per side of the fitted image */
    FM_STILL_ALIGN_BORDER = 64,         /* pixels taken from the reference */
    FM_STILL_ALIGN_MAX_WIDTH = 6016, FM_STILL_ALIGN_MAX_HEIGHT = 4032,
    FM_STILL_ALIGN_LUMA_BYTES =
        (FM_STILL_ALIGN_MAX_WIDTH / FM_STILL_ALIGN_REDUCTION) *
        (FM_STILL_ALIGN_MAX_HEIGHT / FM_STILL_ALIGN_REDUCTION),
    FM_STILL_ALIGN_SCRATCH_BYTES = 8 * 1024 * 1024,
};

struct FM_StillPicture { uint8_t *data; unsigned int width, height, stride; };

enum FM_StillAlignment {
    FM_STILL_ALIGNED,           /* already in place: use the picture as it is */
    FM_STILL_MOVED,             /* resample with `matrix` */
    FM_STILL_UNRELATED          /* no reliable, small enough movement found */
};
struct FM_StillFit {
    int32_t matrix[6];          /* Q16, reference to picture: u = m0 x + m1 y + m4, v = m2 x + m3 y + m5 */
    unsigned int matches, inliers, textured;
    unsigned int displacement;  /* the largest corner movement, Q16 pixels */
};

/* The brightness of rows [first, first + rows) of the reduced image. */
void FM_StillAlign_luma(const struct FM_StillPicture *picture, uint8_t *luma,
                        unsigned int first, unsigned int rows);

/* scratch: FM_STILL_ALIGN_SCRATCH_BYTES, aligned to 8. A picture without enough
 * texture to measure counts as FM_STILL_ALIGNED. */
enum FM_StillAlignment FM_StillAlign_fit(const uint8_t *reference, const uint8_t *picture,
    unsigned int width, unsigned int height, void *scratch, struct FM_StillFit *fit);

/* Renders rows [first, first + rows) of `picture` in the reference's place. The
 * outer FM_STILL_ALIGN_BORDER pixels come from `reference`. */
void FM_StillAlign_rows(const struct FM_StillPicture *reference,
    const struct FM_StillPicture *picture, const struct FM_StillPicture *output,
    const int32_t matrix[6], unsigned int first, unsigned int rows);

#endif
