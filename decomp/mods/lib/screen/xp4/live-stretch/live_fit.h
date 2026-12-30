/* X-Processor 4: the live view video layer geometry. */
#ifndef LIVE_FIT_H
#define LIVE_FIT_H

/* An LCDC sampling step of 0x1000 reads one source pixel per output pixel. */
enum { LIVE_UNITY_STEP = 0x1000 };

/* One display's video layer as the LCDC takes it: the output origin and size on the panel, the
 * source picture's size, and the source steps per output pixel (LIVE_UNITY_STEP = 1:1). */
struct live_layer {
    unsigned int x, y;
    unsigned int width, height;
    unsigned int source_width, source_height;
    unsigned int step_x, step_y;
};

/* For a 1:1 layer (both steps unity, output size equal to the source size) and a factor in
 * hundredths in (100, 200]: keeps the width and the whole source picture, shortens the output by
 * the factor (rounded to the nearest row) and centers it in the stock rectangle, so the live view
 * shows the anamorphic picture at its corrected shape between two bands. Returns 1 when it
 * changed the layer; 0 leaves it as it was. */
int live_fit(struct live_layer *layer, unsigned int ratio);

#endif
