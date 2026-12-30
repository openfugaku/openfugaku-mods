#ifndef FRAMING_GUIDES_DRAWING_H
#define FRAMING_GUIDES_DRAWING_H
/* Every FRAMING GUIDELINE choice as boxes and strokes over a picture, for a
 * renderer that draws shapes rather than OSD rows: a toolkit screen that
 * covers the camera's own overlay while it previews a guide. The geometry
 * is the X70 1.10 overlay's (lib/stock-display/exr2/framing and
 * camera/canvas-guides), in square display pixels. Integer arithmetic only. */

/* The FRAMING GUIDELINE picker's choices, NONE excluded. */
enum {
    FRAMING_GUIDES_GRID_9 = 1,
    FRAMING_GUIDES_GRID_24 = 2,
    FRAMING_GUIDES_HD_FRAMING = 3,
    FRAMING_GUIDES_GOLDEN_RATIO = 4,
    FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT = 5,
    FRAMING_GUIDES_SPIRAL_BOTTOM_RIGHT = 6,
    FRAMING_GUIDES_SPIRAL_TOP_LEFT = 7,
    FRAMING_GUIDES_SPIRAL_TOP_RIGHT = 8,
    FRAMING_GUIDES_DYNAMIC_SYMMETRY = 9,
    /* Coordinates of strokes are in 1/FRAMING_GUIDES_SUBPIXEL pixels. */
    FRAMING_GUIDES_SUBPIXEL = 8,
};

/* A filled box, whole pixels. */
struct framing_guides_box { short x, y, width, height; };
/* A straight stroke centered on the line from (x0, y0) to (x1, y1), in
 * subpixels, `width` subpixels across. */
struct framing_guides_stroke { short x0, y0, x1, y1, width; };

/* Receives each shape as it is drawn, so no caller holds a whole guide: a
 * spiral is tens of strokes, and previews draw on small UI stacks. */
struct framing_guides_sink {
    void (*box)(void *context, const struct framing_guides_box *box);
    void (*stroke)(void *context, const struct framing_guides_stroke *stroke);
    void *context;
};

/* Draws `guide` (FRAMING_GUIDES_GRID_9 .. FRAMING_GUIDES_DYNAMIC_SYMMETRY)
 * over the picture at (left, top, width, height). Returns 0, with nothing
 * drawn, for a value that draws no guide or a picture too small for one. */
int framing_guides_draw(const struct framing_guides_sink *sink, int guide,
                        int left, int top, int width, int height);
#endif
