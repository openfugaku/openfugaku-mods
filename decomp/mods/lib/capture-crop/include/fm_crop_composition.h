#ifndef FM_CROP_COMPOSITION_H
#define FM_CROP_COMPOSITION_H

#include "fm_crop_rect.h"

/* Pure pixel geometry. The caller supplies encoder/canvas alignment and all
 * selected values; no body, menu indexes, frame-size heuristic or storage. */
struct FM_crop_alignment { unsigned int left, height; };
struct FM_crop_composition {
    unsigned int aspect_width, aspect_height; /* both zero keeps the frame shape */
    unsigned int digital_crop;                /* magnification in hundredths, >=100 */
    unsigned int desqueeze;                   /* squeeze in hundredths, >=100 */
    unsigned int matte_border;                /* thousandths of picture width; zero disables */
};
struct FM_crop_layout {
    struct FM_crop_rect picture; /* source after centered digital crop, then aspect */
    struct FM_crop_rect window;  /* encoder source canvas, inside picture */
    struct FM_crop_rect photo;   /* scaled picture destination, inside window */
    unsigned int output_height; /* window height after desqueeze */
};

/* Dimensions: 1..16384; ratio sides: 1..65535 or both zero; factors: 100..10000;
 * matte: 0..249; alignments: even, 2..256. Origins are centered to even rows;
 * horizontal origins obey alignment.left. No buffers are read or allocated.
 * The matte's canvas is cut on the picture's longer sides so that the border has one width all
 * round. A border is at most a quarter of the shorter side. A square keeps its size. Near a square,
 * where the cut is coarser than the border, the two axes' borders differ by up to half a step.
 * Return 1 on success (including an unchanged frame), 0 on invalid input or
 * an unrepresentable crop/matte/desqueeze. Failure leaves *out untouched. */
int FM_crop_compose(unsigned int width, unsigned int height,
                    struct FM_crop_alignment alignment,
                    const struct FM_crop_composition *selection,
                    struct FM_crop_layout *out);

/* Map both edges of the saved window, including any encoder alignment
 * and matte adjustment, into the picture area of a stock preview. */
int FM_crop_preview(unsigned int source_width, unsigned int source_height,
                    struct FM_crop_rect window, struct FM_crop_rect picture,
                    struct FM_crop_rect *out);

#endif
