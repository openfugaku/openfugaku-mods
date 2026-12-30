#ifndef FM_MATTE_BANDS_H
#define FM_MATTE_BANDS_H

#include "fm_matte_inset.h"

/* FM_Matte_inset's job for a resize engine that cannot write where it reads: the photo is made in bands of rows. A band's
 * source rows are scaled into a buffer beside the picture, and a second pass, one to one, brings the finished rows to
 * their place in it. The bands go outward from the row that keeps its place, so that no source row is written over before
 * the last band that needs it has read it.
 *
 * The engine (the X-Processor 4's) scales by a whole number of 1/4096 source pixels a pixel, which it derives from the two
 * sizes, and starts each pass at a source pixel. The plan picks bands that all have the same step and start where the
 * picture's own raster comes back to a whole row, so that they join as if one pass had drawn them. */

enum {
    FM_MATTE_BANDS = 32,
    FM_MATTE_BAND_ONE = 4096,
    FM_MATTE_BAND_WORST = 256,      /* the farthest a band may lie from the common raster, in 1/4096 source rows */
};

struct FM_MatteBand {
    uint32_t source, source_rows;   /* what the first pass reads: rows of the picture */
    uint32_t made;                  /* the rows it makes */
    uint32_t skip;                  /* of them, those above the first that is used: they lack neighbors */
    uint32_t row, rows;             /* the rows used, and their place in the box */
};

struct FM_MatteBands {
    struct FM_crop_rect box;        /* the engine's picture: the photo, and up to 6 columns and 1 row on each side that the border covers */
    uint32_t source_left, source_width;     /* the columns of the picture it reads */
    uint32_t first;                 /* the place of the box's first row, in 1/4096 source rows */
    uint32_t step;                  /* down, in 1/4096 source rows a row */
    uint32_t error;                 /* the farthest any band lies from the common raster, in the same unit */
    uint32_t count;                 /* the first band holds the row that keeps its place */
    struct FM_MatteBand band[FM_MATTE_BANDS];
};

/* A buffer of `rows` rows. False for a layout the engine cannot take or whose bands would not join. */
bool FM_MatteBands_plan(const struct FM_crop_layout *layout, uint32_t rows, struct FM_MatteBands *out);

#endif
